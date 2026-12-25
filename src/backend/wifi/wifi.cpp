#include "backend/wifi/wifi.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <systemd/sd-bus.h>

#include "backend/wifi/backends.hpp"
#include "backend/wifi/detail.hpp"
#include "utils/log.hpp"
#include "utils/memory.hpp"

using namespace std;
using namespace std::chrono_literals;

namespace Wifi {

namespace {

using namespace Detail;

constexpr uint64_t k_call_timeout_us{5'000'000};
constexpr auto     k_scan_duration{12s};
constexpr auto     k_join_duration{90s}; // the daemon gives up earlier, unless it hangs
constexpr auto     k_first_retry{1s};
constexpr auto     k_last_retry{60s};

// In order of preference: NetworkManager may itself run on top of iwd, and then it is the one in charge.
constexpr array k_backends{
	&Nm::k_backend,
#ifdef ANGLAND_HAS_IWD
	&Iwd::k_backend,
#endif
};

// Unique bus name of each daemon, empty while it is not running.
using Owner = array<char, 64>;

array<Owner, k_backends.size()> owners{};
size_t                          pending_probes{};

bool                 is_wanted{};   // between start and stop
chrono::seconds      retry_delay{k_first_retry};
Timer::EventHandle   retry_timer{}; // to look for the system bus again
Timer::EventHandle   join_timer{};

vector<Network>     networks;
vector<string_view> saved_names;

void (*listener)(Update){};

using Utils::release;

void set_owner(size_t index, const char* name) {
	owners[index] = {};
	if(name && strlen(name) < owners[index].size())
		strcpy(owners[index].data(), name);
}

void reset_shared() {
	++generation;
	active       = 0;
	Timer::cancel(scan_timer);
	is_scanning  = false;
	has_loaded   = false;
	end_request();
	aps.clear();
	saved.clear();
	mark(Update::State | Update::Networks);
}

void select_backend() {
	if(pending_probes > 0)
		return;
	retry_delay = k_first_retry;
	mark(Update::State); // even without a daemon: that is known now
	const Backend* wanted{};
	for(size_t i{}; i < k_backends.size() && !wanted; ++i)
		if(owners[i][0] != '\0')
			wanted = k_backends[i];
	if(wanted == backend)
		return;

	if(backend) {
		drop_matches();
		backend->reset();
	}
	reset_shared();
	backend = wanted;
	if(!backend) {
		Log::logger(Log::LogLevel::Debug, "Wifi: no Wi-Fi daemon is running");
		return;
	}
	Log::logger(Log::LogLevel::Debug, "Wifi: using {}", backend->name);
	if(!backend->subscribe()) {
		drop_matches();
		backend = nullptr;
		return;
	}
	backend->load();
}

int on_owner(sd_bus_message* m, void* userdata, sd_bus_error* /*error*/) {
	const char* name{};
	const char* old_owner{};
	const char* new_owner{};
	if(sd_bus_message_read(m, "sss", &name, &old_owner, &new_owner) < 0)
		return 0;
	const size_t index{value_of(userdata)};
	set_owner(index, new_owner);
	Log::logger(Log::LogLevel::Debug,
		"Wifi: {} {}",
		k_backends[index]->name,
		new_owner && *new_owner ? "appeared" : "vanished");
	// A restart keeps the matches, which follow the well-known name.
	if(backend == k_backends[index] && owners[index][0] != '\0')
		reload();
	else
		select_backend();
	return 0;
}

int on_probe(sd_bus_message* m, void* userdata, sd_bus_error* /*error*/) {
	const char* owner{};
	if(!sd_bus_message_is_method_error(m, nullptr) && sd_bus_message_read(m, "s", &owner) >= 0)
		set_owner(value_of(userdata), owner);
	--pending_probes;
	select_backend();
	return 0;
}

// Watches every daemon's name, then asks who owns it; the backend is picked once all have answered.
bool probe() {
	for(size_t i{}; i < k_backends.size(); ++i) {
		void* const  index{reinterpret_cast<void*>(static_cast<uintptr_t>(i))};
		const string rule{DBus::owner_rule(k_backends[i]->service)};
		int          r{sd_bus_add_match_async(bus, nullptr, rule.c_str(), on_owner, nullptr, index)};
		if(r >= 0)
			r = DBus::get_owner_async(bus, k_backends[i]->service, on_probe, index);
		if(r < 0) {
			Log::logger(Log::LogLevel::Warning, "Wifi: watching {} failed: {}", k_backends[i]->name, strerror(-r));
			return false;
		}
		++pending_probes;
	}
	return sd_bus_flush(bus) >= 0;
}

void rebuild() {
	networks.clear();
	const Ap* const   current{find_ap(active)};
	const string_view joined{is_requested ? request_ssid.get() : current ? current->ssid.get() : string_view{}};
	for(const Ap& ap : aps) {
		const string_view ssid{ap.ssid.get()};
		if(ssid.empty())
			continue;
		const auto it{ranges::find(networks, ssid, &Network::ssid)};
		if(it == networks.end()) {
			networks.push_back({
				.ssid      = ssid,
				.strength  = ap.strength,
				.security  = ap.security,
				.is_saved  = ranges::contains(saved, ap.ssid, &Saved::ssid),
				.is_active = ssid == joined,
			});
		} else if(ap.strength > it->strength) {
			it->strength = ap.strength;
			it->security = ap.security;
		}
	}
	ranges::sort(networks, [](const Network& a, const Network& b) {
		if(a.is_active != b.is_active)
			return a.is_active;
		if(a.strength != b.strength)
			return a.strength > b.strength;
		return a.ssid < b.ssid;
	});

	saved_names.clear();
	for(const Saved& s : saved)
		saved_names.push_back(s.ssid.get());
	ranges::sort(saved_names);
	const auto [first, last]{ranges::unique(saved_names)};
	saved_names.erase(first, last);
}

void notify() {
	if(has_flag(changes, Update::Networks))
		rebuild();
	if(const Update u{exchange(changes, Update::None)}; u != Update::None && listener)
		listener(u);
}

void on_scan_timeout() {
	stop_scan();
	notify();
}

/// @brief Frees everything. What start() asked for stays, so that a lost bus is looked for again.
void close() {
	// Matches and the agent hold references to the bus, so they go first.
	if(backend) {
		drop_matches();
		backend->reset();
		backend = nullptr;
	}
	bus = sd_bus_flush_close_unref(bus);
	reset_shared();
	owners         = {};
	pending_probes = 0;
	release(aps);
	release(saved);
	release(networks);
	release(saved_names);
	error   = Error::None;
	changes = Update::None;
	Utils::trim_heap();
}

void open() {
	if(const int r{sd_bus_open_system(&bus)}; r < 0) {
		bus = nullptr;
		Log::logger(Log::LogLevel::Warning, "Wifi: cannot connect to the system bus: {}", strerror(-r));
	} else {
		sd_bus_set_method_call_timeout(bus, k_call_timeout_us);
		if(probe())
			return;
		close();
	}
	Timer::cancel(retry_timer);
	retry_timer = Timer::push(retry_delay, open, 0.f);
	retry_delay = min(2 * retry_delay, chrono::seconds{k_last_retry});
}

// The page is gone, and what it had asked for is over.
void close_if_done() {
	if(bus && !is_wanted && !is_requested)
		close();
}

void on_join_timeout() {
	Log::logger(Log::LogLevel::Warning, "Wifi: joining took too long");
	static_cast<void>(backend && backend->disconnect());
	end_request();
	fail(Error::Failed);
	notify();
	close_if_done();
}

bool begin() {
	error = Error::None;
	if(backend)
		return true;
	error = Error::Failed;
	return false;
}

bool finish(bool is_sent) {
	if(!is_sent && error == Error::None)
		error = Error::Failed;
	return is_sent;
}

}

namespace Detail {

void end_request() {
	Timer::cancel(join_timer);
	request_ssid = {};
	assign(is_requested, false, Update::State | Update::Networks);
}

string_view get_owner() {
	for(size_t i{}; i < k_backends.size(); ++i)
		if(k_backends[i] == backend)
			return owners[i].data();
	return {};
}

void reload() {
	if(!backend)
		return;
	backend->reset();
	reset_shared();
	backend->load();
}

void limit_scan(chrono::microseconds duration) {
	Timer::cancel(scan_timer);
	scan_timer = Timer::push(duration, on_scan_timeout, 0.f);
}

}

void start() {
	if(exchange(is_wanted, true))
		return;
	error       = Error::None;
	retry_delay = k_first_retry;
	if(!bus)
		open();
}

void stop() {
	is_wanted = false;
	Timer::cancel(retry_timer);
	close_if_done();
}

bool is_active() {
	return is_wanted;
}

pollfd get_poll_fd() {
	return DBus::get_poll_fd(bus);
}

optional<chrono::steady_clock::time_point> get_next_deadline() {
	return DBus::get_deadline(bus);
}

void process() {
	if(!bus)
		return;
	int r{};
	while((r = sd_bus_process(bus, nullptr)) > 0) {
	}
	if(r < 0) {
		Log::logger(Log::LogLevel::Warning, "Wifi: lost the system bus: {}", strerror(-r));
		close();
		mark(Update::State | Update::Networks);
		if(is_wanted) {
			Timer::cancel(retry_timer);
			retry_timer = Timer::push(retry_delay, open, 0.f);
		}
	} else if(backend && backend->flush) {
		backend->flush();
	}
	notify();
	close_if_done();
}

void set_listener(void (*l)(Update)) {
	listener = l;
}

State get_state() {
	State s{
		.status      = backend ? backend->get_status() : Status::Unavailable,
		.is_scanning = is_scanning,
		.ssid        = {},
		.strength    = 0,
		.needs_sign_in = needs_sign_in,
		.is_loading    = bus && (pending_probes > 0 || (backend && !has_loaded)),
		.has_service   = backend != nullptr,
		.is_blocked    = is_blocked,
	};
	// Between the old network and the new one the device is nowhere for a moment. That is no news to anybody.
	if(is_requested && s.status >= Status::Disconnected) {
		const Ap* const ap{find_strongest(request_ssid.get())};
		s.status   = Status::Connecting;
		s.ssid     = request_ssid.get();
		s.strength = ap ? ap->strength : uint8_t{};
		return s;
	}
	if(s.status == Status::Connecting || s.status == Status::Connected)
		if(const Ap* const ap{find_ap(active)}) {
			s.ssid     = ap->ssid.get();
			s.strength = ap->strength;
		}
	return s;
}

span<const Network> get_networks() {
	return networks;
}

span<const string_view> get_saved() {
	return saved_names;
}

Error get_error() {
	return error;
}

bool set_enabled(bool is_enabled) {
	return begin() && finish(backend->set_enabled(is_enabled));
}

bool scan() {
	if(!begin())
		return false;
	if(get_state().status < Status::Disconnected || (!is_scanning && !backend->scan()))
		return finish(false);
	limit_scan(k_scan_duration);
	assign(is_scanning, true, Update::State);
	return true;
}

string_view get_login_domain(string_view user) {
	const size_t at{user.rfind('@')};
	if(at == string_view::npos)
		return {};
	const string_view domain{user.substr(at + 1)};
	if(domain.empty() || !domain.contains('.') || ranges::any_of(domain, [](char c) {
		   return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.');
	   }))
		return {};
	// The servers are often beside the one for mail, "radius.college.edu". But never as wide as "ac.uk".
	const string_view parent{domain.substr(domain.find('.') + 1)};
	const size_t      dot{parent.find('.')};
	if(dot == string_view::npos || (parent.find('.', dot + 1) == string_view::npos && dot <= 3 && parent.size() - dot - 1 == 2))
		return domain;
	return parent;
}

namespace {

bool request_join(string_view ssid, const Ap* ap, const Saved* profile, const Login& login) {
	++request;
	if(!finish(backend->connect(ap, profile, login))) {
		end_request();
		return false;
	}
	request_ssid.set(ssid);
	is_requested = true;
	Timer::cancel(join_timer);
	join_timer = Timer::push(k_join_duration, on_join_timeout, 0.f);
	mark(Update::State | Update::Networks);
	rebuild(); // for whoever looks before the first answer
	return true;
}

}

bool connect(string_view ssid, const Login& login) {
	if(!begin())
		return false;

	const Ap* const ap{find_strongest(ssid)};
	if(login.password.empty())
		if(const auto it{ranges::find(saved, ssid, [](const Saved& s) { return s.ssid.get(); })}; it != saved.end())
			return request_join(ssid, ap, &*it, {});

	if(!ap) {
		error = Error::NotFound;
		return false;
	}
	if(ap->security == Security::Wep || (ap->security == Security::Enterprise && !backend->can_login)) {
		error = Error::Unsupported;
		return false;
	}
	if(ap->security == Security::Personal && login.password.empty()) {
		error = Error::WrongPassword;
		return false;
	}
	if(ap->security == Security::Enterprise && (login.user.empty() || login.password.empty())) {
		error = Error::WrongLogin;
		return false;
	}
	return request_join(ssid, ap, nullptr, login);
}

bool disconnect() {
	if(!begin())
		return false;
	end_request();
	return finish(backend->disconnect());
}

bool forget(string_view ssid) {
	if(!begin())
		return false;
	bool is_sent{};
	for(const Saved& s : saved)
		if(s.ssid.get() == ssid)
			is_sent |= backend->forget(s);
	return is_sent;
}

}
