#include "backend/wifi/portal.hpp"

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <systemd/sd-bus.h>

#include "backend/dbus.hpp"
#include "utils/log.hpp"


using namespace std;

namespace {

constexpr const char* k_service{"org.freedesktop.NetworkManager"};
constexpr const char* k_path{"/org/freedesktop/NetworkManager"};
constexpr uint32_t    k_portal{2}; // NMConnectivityState

sd_bus* bus{};
bool    needs_sign_in{};
void (*on_change)(bool){};

void set(uint32_t connectivity) {
	const bool next{connectivity == k_portal};
	if(exchange(needs_sign_in, next) != next)
		on_change(next);
}

int on_changed(sd_bus_message* m, void*, sd_bus_error*) {
	const char* iface{};
	if(sd_bus_message_read(m, "s", &iface) < 0)
		return 0;
	DBus::read_dict(m, [](string_view key, sd_bus_message* value) -> optional<int> {
		if(key != "Connectivity")
			return nullopt;
		uint32_t  connectivity{};
		const int r{sd_bus_message_read(value, "v", "u", &connectivity)};
		if(r >= 0)
			set(connectivity);
		return r;
	});
	return 0;
}

int on_first(sd_bus_message* m, void*, sd_bus_error*) {
	// An error means that NetworkManager is not running: then nobody knows.
	if(uint32_t connectivity{}; !sd_bus_message_get_error(m) && sd_bus_message_read(m, "v", "u", &connectivity) >= 0)
		set(connectivity);
	return 0;
}

int on_owner(sd_bus_message*, void*, sd_bus_error*) {
	set(0);
	return 0;
}

}

namespace Wifi::Portal {

void start(void (*arg_on_change)(bool)) {
	if(bus)
		return;
	on_change = arg_on_change;
	if(const int r{sd_bus_open_system(&bus)}; r < 0) {
		bus = nullptr;
		Log::logger(Log::LogLevel::Warning, "Wifi: cannot watch for sign-in pages: {}", strerror(-r));
		return;
	}
	const string rule{string{"type='signal',sender='"} + k_service + "',path='" + k_path + "',interface='" + DBus::k_props_iface +
		"',member='PropertiesChanged',arg0='" + k_service + "'"};
	sd_bus_add_match_async(bus, nullptr, rule.c_str(), on_changed, nullptr, nullptr);
	sd_bus_add_match_async(bus, nullptr, DBus::owner_rule(k_service).c_str(), on_owner, nullptr, nullptr);
	// Must not start NetworkManager where it is not in use.
	sd_bus_message* m{};
	if(sd_bus_message_new_method_call(bus, &m, k_service, k_path, DBus::k_props_iface, "Get") >= 0 &&
		sd_bus_message_append(m, "ss", k_service, "Connectivity") >= 0 && sd_bus_message_set_auto_start(m, 0) >= 0)
		sd_bus_call_async(bus, nullptr, m, on_first, nullptr, 0);
	sd_bus_message_unref(m);
	process();
}

void stop() {
	bus           = sd_bus_flush_close_unref(bus);
	needs_sign_in = false;
}

pollfd get_poll_fd() {
	if(!bus)
		return {.fd = -1, .events = 0, .revents = 0};
	const int events{sd_bus_get_events(bus)};
	return {.fd = sd_bus_get_fd(bus), .events = static_cast<short>(events > 0 ? events : POLLIN), .revents = 0};
}

void process() {
	int r{};
	while(bus && (r = sd_bus_process(bus, nullptr)) > 0) {
	}
	if(r < 0) {
		Log::logger(Log::LogLevel::Warning, "Wifi: lost the system bus: {}", strerror(-r));
		stop();
	}
}

}
