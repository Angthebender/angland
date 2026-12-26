#include "backend/session/session.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>

#include <systemd/sd-bus.h>

#include "backend/dbus.hpp"
#include "utils/log.hpp"

using namespace std;

namespace {

constexpr const char* k_service{"org.freedesktop.login1"};
constexpr const char* k_path{"/org/freedesktop/login1"};
constexpr const char* k_iface{"org.freedesktop.login1.Manager"};
constexpr uint64_t    k_patience{uint64_t{120} * 1'000'000}; // us; the user may have to type a password first

struct Call {
	const char* ask_{};
	const char* run_{};
};
constexpr array<Call, Session::k_action_count> k_calls{{
	{"CanSuspend", "Suspend"},
	{"CanHibernate", "Hibernate"},
	{"CanReboot", "Reboot"},
	{"CanPowerOff", "PowerOff"},
}};

sd_bus*                              bus{};
array<bool, Session::k_action_count> is_impossible{};
bool                                 is_running{};
bool                                 is_leaving{}; // nobody is interested any more, only the request keeps the connection
void (*on_change)(){};
void (*on_done)(bool){};

void disconnect() {
	bus        = sd_bus_flush_close_unref(bus);
	is_running = is_leaving = false;
}

int on_answer(sd_bus_message* m, void* data, sd_bus_error*) {
	const auto  index{static_cast<size_t>(reinterpret_cast<uintptr_t>(data))};
	const char* answer{};
	// "challenge" asks for a password first, which logind and the polkit agent do by themselves.
	const bool is_ok{!sd_bus_message_get_error(m) && sd_bus_message_read(m, "s", &answer) >= 0 &&
		(string_view{answer} == "yes" || string_view{answer} == "challenge")};
	is_impossible[index] = !is_ok;
	if(on_change)
		on_change();
	return 0;
}

int on_result(sd_bus_message* m, void*, sd_bus_error*) {
	const sd_bus_error* const error{sd_bus_message_get_error(m)};
	if(error)
		Log::logger(Log::LogLevel::Warning, "Session: logind refused: {}", error->message ? error->message : error->name);
	is_running = false;
	if(const auto done{exchange(on_done, nullptr)})
		done(!error);
	return 0;
}

}

namespace Session {

void start(void (*arg_on_change)()) {
	on_change  = arg_on_change;
	is_leaving = false;
	if(!bus)
		if(const int r{sd_bus_open_system(&bus)}; r < 0) {
			bus = nullptr;
			is_impossible.fill(true);
			Log::logger(Log::LogLevel::Warning, "Session: cannot reach logind: {}", strerror(-r));
			return;
		}
	is_impossible = {};
	for(size_t i{}; i < k_calls.size(); ++i)
		sd_bus_call_method_async(
			bus, nullptr, k_service, k_path, k_iface, k_calls[i].ask_, on_answer, reinterpret_cast<void*>(static_cast<uintptr_t>(i)), "");
}

void stop() {
	on_change = nullptr;
	on_done   = nullptr;
	if(is_running)
		is_leaving = true;
	else
		disconnect();
}

bool can(Action action) {
	return !is_impossible[to_underlying(action)];
}

void run(Action action, void (*arg_on_done)(bool)) {
	if(is_running)
		return;
	sd_bus_message* m{};
	int             r{bus ? sd_bus_message_new_method_call(bus, &m, k_service, k_path, k_iface, k_calls[to_underlying(action)].run_) : -ENOTCONN};
	if(r >= 0)
		r = sd_bus_message_append(m, "b", 1); // may ask for a password
	if(r >= 0)
		r = sd_bus_call_async(bus, nullptr, m, on_result, nullptr, k_patience);
	sd_bus_message_unref(m);
	if(r < 0) {
		Log::logger(Log::LogLevel::Warning, "Session: cannot ask logind: {}", strerror(-r));
		arg_on_done(false);
		return;
	}
	is_running = true;
	on_done    = arg_on_done;
}

pollfd get_poll_fd() {
	return DBus::get_poll_fd(bus);
}

optional<chrono::steady_clock::time_point> get_next_deadline() {
	return DBus::get_deadline(bus);
}

void process() {
	int r{};
	while(bus && (r = sd_bus_process(bus, nullptr)) > 0) {
	}
	if(r < 0) {
		Log::logger(Log::LogLevel::Warning, "Session: lost the system bus: {}", strerror(-r));
		const auto done{exchange(on_done, nullptr)};
		disconnect();
		if(done)
			done(false);
	} else if(is_leaving && !is_running) {
		disconnect();
	}
}

}
