#include "backend/sysinfo/usage.hpp"

#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <fcntl.h>
#include <unistd.h>
#include "utils/log.hpp"

using namespace std;
namespace Usage = SysInfo::Usage;

namespace {

struct Percent {
	optional<uint8_t> value_{};
	array<char, 4>    text_{};
	size_t            size_{};

	bool set(optional<uint8_t> v) {
		if(value_ == v)
			return false;
		value_ = v;
		size_  = 0;
		if(v) {
			char* const end{to_chars(text_.data(), text_.data() + text_.size() - 1, *v).ptr};
			*end  = '%';
			size_ = static_cast<size_t>(end - text_.data()) + 1;
		}
		return true;
	}

	[[nodiscard]] string_view get_text() const { return {text_.data(), size_}; }
};

int stat_fd{-1};
int meminfo_fd{-1};

Usage::Times last{};
uint64_t     used{};

Percent cpu{};
Percent memory{};

uint8_t to_percent(uint64_t part, uint64_t whole) {
	return static_cast<uint8_t>((part * 100 + whole / 2) / whole);
}

optional<uint64_t> find_kib(string_view text, string_view key) {
	const size_t pos{text.find(key)};
	if(pos == string_view::npos)
		return nullopt;
	const char* p{text.data() + pos + key.size()};
	const char* end{text.data() + text.size()};
	while(p < end && *p == ' ')
		++p;
	uint64_t v{};
	if(from_chars(p, end, v).ec != errc{})
		return nullopt;
	return v;
}

optional<Usage::Memory> read_memory(int fd) {
	// MemTotal and MemAvailable are the first and third lines, well within 256 bytes.
	array<char, 256> buf{};
	const ssize_t    n{pread(fd, buf.data(), buf.size(), 0)};
	if(n <= 0)
		return nullopt;
	const string_view text{buf.data(), static_cast<size_t>(n)};
	const auto        total{find_kib(text, "MemTotal:")};
	const auto        available{find_kib(text, "MemAvailable:")};
	if(!total || !available || *available > *total || *total == 0)
		return nullopt;
	return Usage::Memory{.used_ = (*total - *available) * 1024, .total_ = *total * 1024};
}

optional<Usage::Times> read_times(int fd) {
	// First line: "cpu  user nice system idle iowait irq softirq steal guest guest_nice".
	array<char, 256> buf{};
	const ssize_t    n{pread(fd, buf.data(), buf.size(), 0)};
	if(n <= 3)
		return nullopt;
	const char*  p{buf.data() + 3};
	const char*  end{buf.data() + n};
	Usage::Times out{};
	// guest and guest_nice are already counted in user and nice.
	for(int i{}; i < 8; ++i) {
		while(p < end && *p == ' ')
			++p;
		uint64_t v{};
		const auto [next, ec]{from_chars(p, end, v)};
		if(ec != errc{})
			return nullopt;
		p = next;
		out.total_ += v;
		if(i == 3 || i == 4)
			out.idle_ += v;
	}
	return out;
}

optional<uint8_t> read_cpu() {
	const auto now{read_times(stat_fd)};
	if(!now)
		return cpu.value_;
	const auto prev{exchange(last, *now)};
	if(prev.total_ == 0)
		return cpu.value_;
	if(now->total_ < prev.total_ || now->idle_ < prev.idle_)
		return nullopt;
	const uint64_t d_total{now->total_ - prev.total_};
	const uint64_t d_idle{now->idle_ - prev.idle_};
	// No ticks elapsed: keep the last value instead of reading 0%.
	if(d_total == 0 || d_idle > d_total)
		return cpu.value_;
	return to_percent(d_total - d_idle, d_total);
}

/// @brief Opens a file for one read.
template<typename Read>
auto read_once(const char* path, Read read) {
	const int  fd{open(path, O_RDONLY | O_CLOEXEC)};
	const auto out{fd == -1 ? nullopt : read(fd)};
	if(fd != -1)
		close(fd);
	return out;
}

}

namespace SysInfo::Usage {

Times read_times() {
	return read_once("/proc/stat", [](int fd) { return ::read_times(fd); }).value_or(Times{});
}

Memory read_memory() {
	return read_once("/proc/meminfo", [](int fd) { return ::read_memory(fd); }).value_or(Memory{});
}

string format_bytes(uint64_t bytes) {
	const double mb{static_cast<double>(bytes) / 1048576.};
	return mb < 999.5 ? format("{:.0f} MB", mb) : format("{:.1f} GB", mb / 1024.);
}

uint64_t get_used_memory() {
	return used;
}

void start() {
	if(stat_fd != -1)
		return;
	meminfo_fd = open("/proc/meminfo", O_RDONLY | O_CLOEXEC);
	stat_fd    = open("/proc/stat", O_RDONLY | O_CLOEXEC);
	if(meminfo_fd == -1 || stat_fd == -1) {
		Log::logger(Log::LogLevel::Warning, "SysInfo: usage start failed: {}", strerror(errno));
		stop();
		return;
	}
	sample();
}

void stop() {
	if(stat_fd != -1)
		close(stat_fd);
	if(meminfo_fd != -1)
		close(meminfo_fd);
	stat_fd      = -1;
	meminfo_fd   = -1;
	last         = {};
	used         = 0;
	cpu.set(nullopt);
	memory.set(nullopt);
}

bool is_active() {
	return stat_fd != -1;
}

bool sample() {
	if(stat_fd == -1)
		return false;
	const auto now{::read_memory(meminfo_fd)};
	const uint64_t used_now{now ? now->used_ : 0};
	const bool     is_share_changed{memory.set(now ? optional{to_percent(now->used_, now->total_)} : nullopt)};
	const bool     is_memory_changed{exchange(used, used_now) != used_now || is_share_changed};
	const bool is_cpu_changed{cpu.set(read_cpu())};
	return is_memory_changed || is_cpu_changed;
}

optional<uint8_t> get_cpu() {
	return cpu.value_;
}

optional<uint8_t> get_memory() {
	return memory.value_;
}

string_view get_cpu_text() {
	return cpu.get_text();
}

string_view get_memory_text() {
	return memory.get_text();
}

}
