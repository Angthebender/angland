#include "backend/devices/airpods.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstring>

#include <endian.h>
#include <sys/socket.h>
#include <unistd.h>

#include "utils/log.hpp"

using namespace std;
using namespace std::chrono_literals;

namespace {

// From the kernel's net/bluetooth/l2cap.h, which has no public copy without the BlueZ headers.
struct L2capAddress {
	sa_family_t family_{};
	uint16_t    channel_{}; // the PSM, little endian
	uint8_t     address_[6]{};
	uint16_t    cid_{};
	uint8_t     address_type_{}; // 0: classic Bluetooth
};
static_assert(sizeof(L2capAddress) == 14);

constexpr int      k_protocol_l2cap{0}; // BTPROTO_L2CAP
constexpr uint16_t k_channel{0x1001};

constexpr auto k_first{400ms}; // BlueZ says "connected" before the device takes channels
constexpr auto k_again{800ms};
constexpr auto k_patience{6s}; // longer than the alert is up, so later is too late

constexpr array<uint8_t, 16> k_hello{0x00, 0x00, 0x04, 0x00, 0x01, 0x00, 0x02};
constexpr array<uint8_t, 10> k_subscribe{0x04, 0x00, 0x04, 0x00, 0x0f, 0x00, 0xff, 0xff, 0xfe, 0xff};
constexpr array<uint8_t, 6>  k_battery{0x04, 0x00, 0x04, 0x00, 0x04, 0x00};

// Parts of a battery packet, five bytes each: part, 1, level, state, 1.
constexpr size_t  k_part_size{5};
constexpr uint8_t k_case{0x08};
constexpr uint8_t k_charging{1};
constexpr uint8_t k_discharging{2};

}

namespace Devices::AirPods {

optional<uint8_t> read_battery(span<const uint8_t> packet) {
	if(packet.size() <= k_battery.size() || !ranges::equal(packet.first(k_battery.size()), k_battery))
		return {};
	const size_t count{packet[k_battery.size()]};
	const auto   parts{packet.subspan(k_battery.size() + 1)};
	if(count == 0 || parts.size() < count * k_part_size)
		return {};
	optional<uint8_t> worn{}, charging{};
	for(size_t i{}; i < count; ++i) {
		const auto    part{parts.subspan(i * k_part_size, k_part_size)};
		const uint8_t level{part[2]};
		if(part[0] == k_case || level > 100)
			continue;
		// One in the case charges; the one in the ear is what counts.
		if(part[3] == k_discharging)
			worn = min(worn.value_or(level), level);
		else if(part[3] == k_charging)
			charging = min(charging.value_or(level), level);
	}
	return worn ? worn : charging;
}

optional<array<uint8_t, 6>> read_address(string_view path) {
	constexpr string_view k_prefix{"/dev_"};
	const size_t          at{path.rfind(k_prefix)};
	if(at == string_view::npos)
		return {};
	const string_view text{path.substr(at + k_prefix.size())};
	if(text.size() != 17)
		return {};
	array<uint8_t, 6> out{};
	for(size_t i{}; i < out.size(); ++i) {
		const char* const begin{text.data() + i * 3};
		const auto        result{from_chars(begin, begin + 2, out[out.size() - 1 - i], 16)};
		if(result.ec != errc{} || result.ptr != begin + 2 || (i + 1 < out.size() && begin[2] != '_'))
			return {};
	}
	return out;
}

Link::~Link() {
	close();
}

void Link::ask(string_view id, Clock::time_point now) {
	close();
	if(!read_address(id))
		return;
	id_      = id;
	step_    = Step::Waiting;
	next_    = now + k_first;
	give_up_ = now + k_patience;
}

void Link::ask(string_view id, int fd, Clock::time_point now) {
	close();
	id_      = id;
	fd_      = fd;
	step_    = Step::Connecting;
	give_up_ = now + k_patience;
}

void Link::drop(string_view id) {
	if(id == id_)
		close();
}

void Link::close() {
	hang_up();
	step_ = Step::Idle;
	id_.clear();
}

void Link::hang_up() {
	if(fd_ != -1)
		::close(fd_);
	fd_ = -1;
}

pollfd Link::get_poll_fd() const {
	return {.fd = fd_, .events = static_cast<short>(step_ == Step::Connecting ? POLLOUT : POLLIN), .revents = 0};
}

optional<Link::Clock::time_point> Link::get_deadline() const {
	if(step_ == Step::Idle)
		return {};
	return step_ == Step::Waiting ? min(next_, give_up_) : give_up_;
}

void Link::connect(Clock::time_point now) {
	const auto address{read_address(id_)};
	fd_ = socket(AF_BLUETOOTH, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, k_protocol_l2cap);
	if(!address || fd_ == -1)
		return close(); // no Bluetooth in this kernel
	L2capAddress to{.family_ = AF_BLUETOOTH, .channel_ = htole16(k_channel)};
	ranges::copy(*address, to.address_);
	if(::connect(fd_, reinterpret_cast<const sockaddr*>(&to), sizeof(to)) == 0 || errno == EINPROGRESS || errno == EAGAIN)
		step_ = Step::Connecting;
	else
		retry(now);
}

void Link::retry(Clock::time_point now) {
	hang_up();
	step_ = Step::Waiting;
	next_ = now + k_again;
}

bool Link::send(span<const uint8_t> packet) const {
	return ::send(fd_, packet.data(), packet.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(packet.size());
}

optional<uint8_t> Link::process(Clock::time_point now) {
	if(step_ == Step::Idle)
		return {};
	if(now >= give_up_) {
		Log::logger(Log::LogLevel::Debug, "Devices: AirPods did not tell their battery");
		close();
		return {};
	}
	if(step_ == Step::Waiting) {
		if(now >= next_)
			connect(now);
		return {};
	}
	if(step_ == Step::Connecting) {
		pollfd state{get_poll_fd()};
		if(poll(&state, 1, 0) <= 0)
			return {};
		int       error{};
		socklen_t size{sizeof(error)};
		if(getsockopt(fd_, SOL_SOCKET, SO_ERROR, &error, &size) == -1 || error != 0 || !send(k_hello)) {
			retry(now);
			return {};
		}
		step_ = Step::Greeted;
	}
	array<uint8_t, 1024> buffer{};
	while(true) {
		const ssize_t n{recv(fd_, buffer.data(), buffer.size(), MSG_DONTWAIT)};
		if(n == -1 && errno == EINTR)
			continue;
		if(n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK))
			return {};
		if(n <= 0) {
			retry(now);
			return {};
		}
		if(step_ == Step::Greeted) {
			if(!send(k_subscribe)) {
				retry(now);
				return {};
			}
			step_ = Step::Subscribed;
		}
		if(const auto level{read_battery(span{buffer}.first(static_cast<size_t>(n)))}) {
			hang_up();
			step_ = Step::Idle;
			return level;
		}
	}
}

}
