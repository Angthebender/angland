#include "backend/screens.hpp"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include <wayland-client.h>

#include "backend/wayland.hpp"
#include "ext-idle-notify-v1-client-protocol.h"
#include "utils/log.hpp"
#include "wlr-output-power-management-unstable-v1-client-protocol.h"

using namespace std;

namespace {

constexpr uint32_t k_rest{700}; // ms without input: enough to let go of the mouse or the keys

struct Monitor {
	uint32_t              global_{};
	wl_output*            output_{};
	zwlr_output_power_v1* power_{};
};

enum class Phase : uint8_t {
	Light,
	Waiting, // for the hands to rest
	Dark,
};

wl_registry*                   registry{};
wl_callback*                   listed{}; // until the first list of what there is has arrived
wl_seat*                       seat{};
ext_idle_notifier_v1*          notifier{};
ext_idle_notification_v1*      notification{};
zwlr_output_power_manager_v1*  manager{};
vector<Monitor>                monitors{};
Phase                          phase{};
bool                           is_wanted{}; // darken() came before the list
void (*on_wake)(){};

void drop_power(Monitor& m) {
	if(m.power_)
		zwlr_output_power_v1_destroy(exchange(m.power_, nullptr));
}

void drop_monitor(Monitor& m) {
	drop_power(m);
	if(wl_output_get_version(m.output_) >= WL_OUTPUT_RELEASE_SINCE_VERSION)
		wl_output_release(m.output_);
	else
		wl_output_destroy(m.output_);
}

void release() {
	for(Monitor& m : monitors)
		drop_monitor(m);
	monitors.clear();
	if(notification)
		ext_idle_notification_v1_destroy(exchange(notification, nullptr));
	if(notifier)
		ext_idle_notifier_v1_destroy(exchange(notifier, nullptr));
	if(manager)
		zwlr_output_power_manager_v1_destroy(exchange(manager, nullptr));
	if(seat)
		wl_seat_destroy(exchange(seat, nullptr));
	if(listed)
		wl_callback_destroy(exchange(listed, nullptr));
	if(registry)
		wl_registry_destroy(exchange(registry, nullptr));
	phase     = Phase::Light;
	is_wanted = false;
}

constexpr zwlr_output_power_v1_listener k_power_listener{
	.mode   = [](void*, zwlr_output_power_v1*, uint32_t) {},
	.failed = [](void*, zwlr_output_power_v1* power) {
		if(const auto it{ranges::find(monitors, power, &Monitor::power_)}; it != monitors.end())
			drop_power(*it);
	},
};

void set_power(bool is_on) {
	for(Monitor& m : monitors) {
		if(!m.power_) {
			m.power_ = zwlr_output_power_manager_v1_get_output_power(manager, m.output_);
			zwlr_output_power_v1_add_listener(m.power_, &k_power_listener, nullptr);
		}
		zwlr_output_power_v1_set_mode(m.power_, is_on ? ZWLR_OUTPUT_POWER_V1_MODE_ON : ZWLR_OUTPUT_POWER_V1_MODE_OFF);
	}
}

void on_idled(void*, ext_idle_notification_v1*) {
	if(phase != Phase::Waiting)
		return;
	phase = Phase::Dark;
	set_power(false);
}

void on_resumed(void*, ext_idle_notification_v1*) {
	if(phase != Phase::Dark)
		return;
	phase = Phase::Light;
	set_power(true); // also one that was plugged in meanwhile
	ext_idle_notification_v1_destroy(exchange(notification, nullptr));
	if(on_wake)
		on_wake();
	else
		release();
}

constexpr ext_idle_notification_v1_listener k_idle_listener{.idled = on_idled, .resumed = on_resumed};

constexpr wl_seat_listener k_seat_listener{
	.capabilities = [](void*, wl_seat*, uint32_t) {},
	.name         = [](void*, wl_seat*, const char*) {},
};

constexpr wl_output_listener k_output_listener{
	.geometry    = [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
	.mode        = [](void*, wl_output*, uint32_t, int32_t, int32_t, int32_t) {},
	.done        = [](void*, wl_output*) {},
	.scale       = [](void*, wl_output*, int32_t) {},
	.name        = [](void*, wl_output*, const char*) {},
	.description = [](void*, wl_output*, const char*) {},
};

void on_global(void*, wl_registry* r, uint32_t name, const char* interface, uint32_t version) {
	const string_view what{interface};
	if(what == wl_output_interface.name) {
		wl_output* const output{static_cast<wl_output*>(wl_registry_bind(r, name, &wl_output_interface, min(version, 3u)))};
		wl_output_add_listener(output, &k_output_listener, nullptr);
		monitors.push_back({.global_ = name, .output_ = output});
	} else if(what == wl_seat_interface.name && !seat) {
		seat = static_cast<wl_seat*>(wl_registry_bind(r, name, &wl_seat_interface, 1));
		wl_seat_add_listener(seat, &k_seat_listener, nullptr);
	} else if(what == ext_idle_notifier_v1_interface.name && version >= EXT_IDLE_NOTIFIER_V1_GET_INPUT_IDLE_NOTIFICATION_SINCE_VERSION) {
		// The older one never rests while a film plays, and then it would never see anybody come back either.
		notifier = static_cast<ext_idle_notifier_v1*>(wl_registry_bind(r, name, &ext_idle_notifier_v1_interface, 2));
	} else if(what == zwlr_output_power_manager_v1_interface.name) {
		manager = static_cast<zwlr_output_power_manager_v1*>(wl_registry_bind(r, name, &zwlr_output_power_manager_v1_interface, 1));
	}
}

void on_global_remove(void*, wl_registry*, uint32_t name) {
	const auto it{ranges::find(monitors, name, &Monitor::global_)};
	if(it == monitors.end())
		return;
	drop_monitor(*it);
	monitors.erase(it);
}

constexpr wl_registry_listener k_registry_listener{.global = on_global, .global_remove = on_global_remove};

void on_listed(void*, wl_callback*, uint32_t) {
	wl_callback_destroy(exchange(listed, nullptr));
	if(!exchange(is_wanted, false))
		return;
	Screens::darken();
	if(phase == Phase::Light && on_wake)
		on_wake(); // it cannot be done, so nobody has to wait for it
}

constexpr wl_callback_listener k_listed_listener{.done = on_listed};

}

namespace Screens {

void open(void (*arg_on_wake)()) {
	on_wake = arg_on_wake;
	if(registry)
		return;
	registry = wl_display_get_registry(Wayland::get_display());
	wl_registry_add_listener(registry, &k_registry_listener, nullptr);
	listed = wl_display_sync(Wayland::get_display());
	wl_callback_add_listener(listed, &k_listed_listener, nullptr);
}

bool can_darken() {
	return listed || (seat && notifier && manager);
}

void darken() {
	if(!registry || phase != Phase::Light)
		return;
	if(listed) {
		is_wanted = true;
		return;
	}
	if(!can_darken()) {
		Log::logger(Log::LogLevel::Warning, "Screens: the compositor cannot turn the monitors off, or not tell when somebody is back");
		return;
	}
	phase        = Phase::Waiting;
	notification = ext_idle_notifier_v1_get_input_idle_notification(notifier, k_rest, seat);
	ext_idle_notification_v1_add_listener(notification, &k_idle_listener, nullptr);
}

void close() {
	on_wake = nullptr;
	if(phase != Phase::Dark)
		release();
}

void shutdown() {
	on_wake = nullptr;
	if(phase == Phase::Dark)
		set_power(true);
	release();
	if(wl_display* const display{Wayland::get_display()})
		wl_display_flush(display);
}

}
