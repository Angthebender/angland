#include "backend/effects/compositor_effects.hpp"

#include <algorithm>

#include "backend/effects/backend.hpp"
#include "backend/wayland.hpp"
#include "backend/wminfo/detect.hpp"
#include "utils/log.hpp"
#include <vector>

using namespace std;
using CompositorEffects::Detail::Backend;
using CompositorEffects::Detail::Event;

namespace {

const Backend* backend{};
float          threshold{};
vector<void (*)(string_view, string_view)> event_listeners{};

const Backend* find_backend() {
	switch(WmInfo::detect_compositor().compositor) {
		case WmInfo::Compositor::Hyprland: return &CompositorEffects::Detail::hyprland_backend();
		case WmInfo::Compositor::Sway: return &CompositorEffects::Detail::swayfx_backend();
		default: return nullptr;
	}
}

bool apply() {
	const bool is_shaped{backend->apply_(threshold)};
	Wayland::set_blur_shaped(is_shaped);
	Log::logger(Log::LogLevel::Debug, "Compositor effects: alpha-shaped blur {}", is_shaped ? "on" : "off");
	return is_shaped;
}

}

namespace CompositorEffects::Detail {

void tell(string_view name, string_view data) {
	for(auto* const listener : event_listeners)
		listener(name, data);
}

}

namespace CompositorEffects {

void add_event_listener(void (*listener)(string_view, string_view)) {
	event_listeners.push_back(listener);
}

void remove_event_listener(void (*listener)(string_view, string_view)) {
	erase(event_listeners, listener);
}

void start(float tint_alpha) {
	if(backend)
		return;
	const Backend* found{find_backend()};
	if(!found || !found->start_())
		return;
	backend = found;
	// Halfway into the antialiased edge, where the drawn shape's own coverage crosses one half.
	threshold = clamp(tint_alpha, 0.f, 1.f) * .5f;
	// Without the needed effect the plain blur region stays. Reloads still matter where windows have a gap or
	// shortcuts are bound; elsewhere nothing is left to listen for.
	if(!apply() && !backend->get_window_gap_)
		stop();
}

void set_tint(float tint_alpha) {
	const float next{clamp(tint_alpha, 0.f, 1.f) * .5f};
	if(!backend || next == threshold)
		return;
	threshold = next;
	static_cast<void>(apply());
}

void stop() {
	if(!backend)
		return;
	backend->stop_();
	backend = nullptr;
	Wayland::set_blur_shaped(false);
}

int get_fd() {
	return backend ? backend->get_fd_() : -1;
}

int get_window_gap() {
	return backend && backend->get_window_gap_ ? backend->get_window_gap_() : 0;
}

string_view get_focused_monitor() {
	return backend && backend->get_focused_monitor_ ? backend->get_focused_monitor_() : string_view{};
}

bool process() {
	if(!backend)
		return false;
	switch(backend->process_()) {
		case Event::None: break;
		case Event::Reapply: static_cast<void>(apply()); return true;
		case Event::Closed: stop(); break;
	}
	return false;
}

}
