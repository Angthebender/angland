// This translation unit owns the native Wayland and layer-shell state; the
// graphics-API surface lives in GpuSurface.
//

#include "backend/wayland.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include <linux/input-event-codes.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/timerfd.h>
#include <unistd.h>
#include <wayland-client-core.h>
#include <wayland-client-protocol.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include "backend/timer.hpp"
#include "ext-background-effect-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "hyprland-ctm-control-v1-client-protocol.h"
#include "gpu/gpu_surface.hpp"
#include "utils/log.hpp"
#include "viewporter-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

using namespace std;

namespace {

template<auto DeleteFunc>
struct DeleteWayland {
	void operator()(auto* ptr) const {
		if(ptr) {
			DeleteFunc(ptr);
		}
	}
};

unique_ptr<wl_display, DeleteWayland<wl_display_disconnect> >                display{nullptr};
unique_ptr<wl_registry, DeleteWayland<wl_registry_destroy> >                 registry{nullptr};
unique_ptr<wl_compositor, DeleteWayland<wl_compositor_destroy> >             compositor{nullptr};
unique_ptr<zwlr_layer_shell_v1, DeleteWayland<zwlr_layer_shell_v1_destroy> > layer_shell{nullptr};
unique_ptr<wp_fractional_scale_manager_v1, DeleteWayland<wp_fractional_scale_manager_v1_destroy> >
fractional_scale_manager{nullptr};
unique_ptr<wp_viewporter, DeleteWayland<wp_viewporter_destroy> > viewporter{nullptr};
unique_ptr<wl_seat, DeleteWayland<wl_seat_release> > seat{nullptr};
unique_ptr<wl_pointer, DeleteWayland<wl_pointer_release> > pointer{nullptr};
unique_ptr<wl_keyboard, DeleteWayland<wl_keyboard_release> > keyboard{nullptr};
// Declared context → keymap → state so static destruction releases them in reverse.
unique_ptr<xkb_context, DeleteWayland<xkb_context_unref> > xkb_ctx{nullptr};
unique_ptr<xkb_keymap, DeleteWayland<xkb_keymap_unref> > xkb_map{nullptr};
unique_ptr<xkb_state, DeleteWayland<xkb_state_unref> > xkb_kb_state{nullptr};
unique_ptr<ext_background_effect_manager_v1, DeleteWayland<ext_background_effect_manager_v1_destroy> > effect_manager{
	nullptr};

struct SurfaceRect {
	int32_t x{}, y{}, width{}, height{};
	bool    operator==(const SurfaceRect&) const = default;
};

// One layer surface. Its size never changes while the island moves: resizing a centered layer makes the compositor
// re-center it a frame before or after the matching buffer (and Hyprland animates the difference), which throws the
// island sideways. The pill moves inside this transparent, click-through surface instead.
// Members are declared parent first, so they are destroyed in reverse.
struct Output {
	unique_ptr<wl_surface, DeleteWayland<wl_surface_destroy> >                       surface{};
	unique_ptr<wp_fractional_scale_v1, DeleteWayland<wp_fractional_scale_v1_destroy> > fractional_scale{};
	unique_ptr<wp_viewport, DeleteWayland<wp_viewport_destroy> >                      viewport{};
	unique_ptr<ext_background_effect_surface_v1, DeleteWayland<ext_background_effect_surface_v1_destroy> > effect{};
	unique_ptr<zwlr_layer_surface_v1, DeleteWayland<zwlr_layer_surface_v1_destroy> >  layer{};
	unique_ptr<wl_callback, DeleteWayland<wl_callback_destroy> >                      frame_callback{};
	GpuSurface::WindowPtr                                                            window{};

	uint32_t                              global{}; // registry name of the monitor, 0 when the compositor picks one
	float                                 preferred_scale{1.f};
	std::chrono::steady_clock::time_point frame_requested{};
	bool                                  needs_frame{true};
	bool                                  is_closed{};

	// What the compositor was last told, so only changes are sent.
	vector<array<int32_t, 4> > blur_sent{};
	bool                       has_sent_blur{};
	SurfaceRect                input_sent{-1, -1, -1, -1};
	SurfaceRect                drawn{}; // where the island was in the last frame
	int32_t                    zone_sent{-1};
	uint32_t                   keyboard_sent{ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE};
};

struct Monitor {
	uint32_t                                                global{};
	unique_ptr<wl_output, DeleteWayland<wl_output_destroy> > output{};
};

vector<Monitor>             monitors{};
vector<unique_ptr<Output> > outputs{};
Output*                     current{};      // the one being drawn
Output*                     pointer_on{};   // the one under the pointer
Output*                     keyboard_on{};  // the one asking for or holding keyboard focus
bool                        should_cover_all{true};
bool                        has_monitor_change{};

unique_ptr<hyprland_ctm_control_manager_v1, DeleteWayland<hyprland_ctm_control_manager_v1_destroy> > ctm_manager{};
uint32_t        ctm_global{};
uint32_t        ctm_version{};
bool            is_ctm_blocked{};
float           warmth_now{};
constexpr float k_warm_green_cut{.2f}; // about 4000 K together
constexpr float k_warm_blue_cut{.4f};

uint32_t    wanted_width{};
uint32_t    wanted_height{};
uint32_t    surface_width{};
uint32_t    surface_height{};
uint32_t    buffer_width{};
uint32_t    buffer_height{};
float       surface_scale{1.0f}; // the sharpest monitor's; the others are scaled down from it
int32_t     exclusive_zone{};
SurfaceRect input_rect{};
SurfaceRect island_rect{};

float pointer_x{};
float pointer_y{};
bool  is_pointer_motion_pending{};
float pending_scroll{};
bool  has_pointer_frames{}; // wl_pointer >= v5 groups events with wl_pointer.frame
bool  has_pending_redraw{false};

void frame_done(void* data, wl_callback*, uint32_t) {
	static_cast<Output*>(data)->frame_callback.reset();
}

constexpr wl_callback_listener k_frame_listener{.done = frame_done};

Output* find_output(const wl_surface* surface) {
	const auto it{ranges::find_if(outputs, [surface](const auto& o) { return o->surface.get() == surface; })};
	return it == outputs.end() ? nullptr : it->get();
}

int wayland_fd{-1};

Wayland::PointerCallbacks pointer_callbacks{};

Wayland::KeyboardCallbacks keyboard_callbacks{};
bool                       is_keyboard_focused{};
bool                       is_keyboard_focusable{};
// ON_DEMAND only gets focus on hover or click, so focus is taken with EXCLUSIVE and
// handed back to ON_DEMAND once it arrives; other windows can take it again from there.
bool                       is_grabbing_keyboard{};
int32_t                    repeat_rate{};  // keys per second; 0 disables repeat
int32_t                    repeat_delay{}; // ms
uint32_t                   repeat_key{};   // XKB keycode
Timer::EventHandle         repeat_timer{};

struct BlurShape {
	float x_{}, y_{}, width_{}, height_{}, radius_{};
};

bool                       is_blur_capable{false};
bool                       is_blur_enabled{false};
bool                       has_blur_warned{false};
bool                       is_blur_shaped{false};
BlurShape                  blur_shape{};
vector<array<int32_t, 4> > blur_scratch{};

void ctm_blocked(void*, hyprland_ctm_control_manager_v1*) {
	Log::logger(Log::LogLevel::Warning, "Another program controls the screen colors, Night Mode has no effect");
	is_ctm_blocked = true;
}

constexpr hyprland_ctm_control_manager_v1_listener k_ctm_listener{
	.blocked = ctm_blocked,
};

void effect_capabilities(void*, ext_background_effect_manager_v1*, uint32_t flags) {
	const bool is_capable{(flags & EXT_BACKGROUND_EFFECT_MANAGER_V1_CAPABILITY_BLUR) != 0};
	if(is_capable != is_blur_capable) {
		is_blur_capable = is_capable;
		for(const auto& o : outputs)
			o->has_sent_blur = false;
		has_pending_redraw = true;
	}
	Log::logger(Log::LogLevel::Debug, "Background effect capabilities: 0x{:x}", flags);
}

constexpr ext_background_effect_manager_v1_listener k_effect_manager_listener{
	.capabilities = effect_capabilities,
};

void build_blur_rects(const BlurShape& shape, vector<array<int32_t, 4> >& out) {
	out.clear();
	if(!(shape.width_ > 0.f) || !(shape.height_ > 0.f))
		return;
	if(is_blur_shaped) {
		const int left{static_cast<int>(floor(shape.x_))};
		const int top{static_cast<int>(floor(shape.y_))};
		out.push_back({left,
		               top,
		               static_cast<int>(ceil(shape.x_ + shape.width_)) - left,
		               static_cast<int>(ceil(shape.y_ + shape.height_)) - top,});
		return;
	}
	const float r{clamp(shape.radius_, 0.f, min(shape.width_, shape.height_) * 0.5f)};
	const float top_center{shape.y_ + r};
	const float bottom_center{shape.y_ + shape.height_ - r};
	// Most compositors clip blur to whole logical pixels without looking at alpha: keep every strip inside the curve,
	// since blur past the drawn edge shows far more than an unblurred rim inside it.
	const int   first_row{static_cast<int>(ceil(shape.y_))};
	const int   last_row{static_cast<int>(floor(shape.y_ + shape.height_))};

	for(int row{first_row}; row < last_row; ++row) {
		// Distance from the corner circle center to the row edge farther from it: the narrowest the curve gets.
		float d{0.f};
		if(static_cast<float>(row) < top_center)
			d = top_center - static_cast<float>(row);
		else if(static_cast<float>(row + 1) > bottom_center)
			d = static_cast<float>(row + 1) - bottom_center;
		const float inset{d > 0.f ? r - sqrt(max(0.f, r * r - d * d)) : 0.f};
		const int   left{static_cast<int>(ceil(shape.x_ + inset))};
		const int   right{static_cast<int>(floor(shape.x_ + shape.width_ - inset))};
		if(right <= left)
			continue;

		if(!out.empty()) {
			auto& last{out.back()};
			if(last[0] == left && last[2] == right - left && last[1] + last[3] == row) {
				++last[3];
				continue;
			}
		}
		out.push_back({left, row, right - left, 1});
	}
}

void flush_blur(Output& o) {
	if(!o.effect || !is_blur_capable)
		return;

	if(is_blur_enabled)
		build_blur_rects(blur_shape, blur_scratch);
	else
		blur_scratch.clear();

	if(o.has_sent_blur && blur_scratch == o.blur_sent)
		return;

	if(blur_scratch.empty()) {
		ext_background_effect_surface_v1_set_blur_region(o.effect.get(), nullptr);
	} else {
		wl_region* region{wl_compositor_create_region(compositor.get())};
		if(!region) {
			Log::logger(Log::LogLevel::Error, "Failed to create blur region");
			return;
		}
		for(const auto& [x, y, w, h] : blur_scratch)
			wl_region_add(region, x, y, w, h);
		ext_background_effect_surface_v1_set_blur_region(o.effect.get(), region);
		wl_region_destroy(region);
	}
	o.blur_sent.swap(blur_scratch);
	o.has_sent_blur = true;
}

// Clicks outside the island reach the window below.
void flush_input(Output& o) {
	if(o.input_sent == input_rect)
		return;
	wl_region* region{wl_compositor_create_region(compositor.get())};
	if(!region)
		return;
	if(input_rect.width > 0 && input_rect.height > 0)
		wl_region_add(region, input_rect.x, input_rect.y, input_rect.width, input_rect.height);
	wl_surface_set_input_region(o.surface.get(), region);
	wl_region_destroy(region);
	o.input_sent = input_rect;
}

void flush_zone(Output& o) {
	if(exchange(o.zone_sent, exclusive_zone) != exclusive_zone)
		zwlr_layer_surface_v1_set_exclusive_zone(o.layer.get(), exclusive_zone);
}

void flush_pointer_motion() {
	if(exchange(is_pointer_motion_pending, false) && pointer_callbacks.motion_) {
		pointer_callbacks.motion_(pointer_x, pointer_y, static_cast<float>(surface_width) * .5f);
	}
}

void flush_pointer_scroll() {
	if(const float dy{exchange(pending_scroll, 0.f)}; dy != 0.f && pointer_callbacks.scroll_)
		pointer_callbacks.scroll_(dy);
}

void queue_pointer_motion(wl_fixed_t surface_x, wl_fixed_t surface_y) {
	pointer_x = static_cast<float>(wl_fixed_to_double(surface_x));
	pointer_y = static_cast<float>(wl_fixed_to_double(surface_y));

	is_pointer_motion_pending = true;
	if(!has_pointer_frames) {
		flush_pointer_motion();
	}
}

void release_pointer_focus() {
	if(!exchange(pointer_on, nullptr)) {
		return;
	}
	is_pointer_motion_pending = false;
	pending_scroll            = 0.f;
	if(pointer_callbacks.leave_) {
		pointer_callbacks.leave_();
	}
}

Wayland::PointerButton to_pointer_button(uint32_t button) {
	switch(button) {
		case BTN_LEFT:
			return Wayland::PointerButton::Left;
		case BTN_RIGHT:
			return Wayland::PointerButton::Right;
		case BTN_MIDDLE:
			return Wayland::PointerButton::Middle;
		default:
			return Wayland::PointerButton::Other;
	}
}

void pointer_enter(void*,
	wl_pointer*,
	uint32_t,
	wl_surface* entered_surface,
	wl_fixed_t  surface_x,
	wl_fixed_t  surface_y) {
	pointer_on = find_output(entered_surface);
	if(!pointer_on)
		return;
	if(pointer_callbacks.enter_)
		pointer_callbacks.enter_();
	queue_pointer_motion(surface_x, surface_y);
}

void pointer_leave(void*, wl_pointer*, uint32_t, wl_surface* left_surface) {
	if(pointer_on && pointer_on->surface.get() == left_surface)
		release_pointer_focus();
}

void pointer_motion(void*, wl_pointer*, uint32_t, wl_fixed_t surface_x, wl_fixed_t surface_y) {
	if(pointer_on) {
		queue_pointer_motion(surface_x, surface_y);
	}
}

void pointer_button(void*, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) {
	if(!pointer_on) {
		return;
	}

	// The press must be hit-tested at the position it happened at.
	flush_pointer_motion();

	if(pointer_callbacks.button_) {
		pointer_callbacks.button_(to_pointer_button(button), state == WL_POINTER_BUTTON_STATE_PRESSED);
	}
}

void pointer_axis(void*, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t value) {
	if(!pointer_on || axis != WL_POINTER_AXIS_VERTICAL_SCROLL)
		return;
	pending_scroll += static_cast<float>(wl_fixed_to_double(value));
	if(!has_pointer_frames)
		flush_pointer_scroll();
}

void pointer_frame(void*, wl_pointer*) {
	flush_pointer_motion();
	flush_pointer_scroll();
}

void pointer_axis_source(void*, wl_pointer*, uint32_t) {
}

void pointer_axis_stop(void*, wl_pointer*, uint32_t, uint32_t) {
}

void pointer_axis_discrete(void*, wl_pointer*, uint32_t, int32_t) {
}

constexpr wl_pointer_listener k_pointer_listener{
	.enter                   = pointer_enter,
	.leave                   = pointer_leave,
	.motion                  = pointer_motion,
	.button                  = pointer_button,
	.axis                    = pointer_axis,
	.frame                   = pointer_frame,
	.axis_source             = pointer_axis_source,
	.axis_stop               = pointer_axis_stop,
	.axis_discrete           = pointer_axis_discrete,
	.axis_value120           = nullptr,
	.axis_relative_direction = nullptr,
#ifdef WL_POINTER_WARP_SINCE_VERSION
	.warp = nullptr,
#endif
};

uint8_t get_modifiers() {
	constexpr array<pair<const char*, Wayland::KeyModifier>, 4> k_names{{
		{XKB_MOD_NAME_SHIFT, Wayland::KeyModifier::Shift},
		{XKB_MOD_NAME_CTRL, Wayland::KeyModifier::Ctrl},
		{XKB_VMOD_NAME_ALT, Wayland::KeyModifier::Alt},
		{XKB_VMOD_NAME_SUPER, Wayland::KeyModifier::Super},
	}};
	uint8_t flags{};
	for(const auto& [name, modifier] : k_names) {
		if(xkb_state_mod_name_is_active(xkb_kb_state.get(), name, XKB_STATE_MODS_EFFECTIVE) > 0)
			flags |= to_underlying(modifier);
	}
	return flags;
}

void emit_key(uint32_t code, bool is_repeat) {
	if(!keyboard_callbacks.key)
		return;
	array<char, 64> utf8{};
	const int       length{xkb_state_key_get_utf8(xkb_kb_state.get(), code, utf8.data(), utf8.size())};
	string_view     text{utf8.data(), static_cast<size_t>(clamp(length, 0, static_cast<int>(utf8.size()) - 1))};
	// Enter, Backspace, Escape, Ctrl+letter etc. come out as C0 controls; consumers match their keysym instead.
	if(text.size() == 1 && (static_cast<unsigned char>(text[0]) < 0x20 || text[0] == 0x7f))
		text = {};
	keyboard_callbacks.key({
		.keysym    = xkb_state_key_get_one_sym(xkb_kb_state.get(), code),
		.modifiers = get_modifiers(),
		.text      = text,
		.is_repeat = is_repeat,
	});
}

void stop_repeat() {
	Timer::cancel(repeat_timer);
	repeat_timer = {};
	repeat_key   = 0;
}

void on_repeat() {
	repeat_timer = {};
	if(!is_keyboard_focused || !xkb_kb_state || repeat_key == 0 || repeat_rate <= 0)
		return;
	repeat_timer = Timer::push(chrono::microseconds{1'000'000 / repeat_rate}, on_repeat, 0.f);
	emit_key(repeat_key, true);
}

void release_keyboard_focus() {
	stop_repeat();
	if(exchange(is_keyboard_focused, false) && keyboard_callbacks.leave)
		keyboard_callbacks.leave();
}

void keyboard_keymap(void*, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
	if(format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
		close(fd);
		return;
	}
	// Since wl_seat v7 the compositor may share the fd read-only, so it must be mapped private.
	void* const data{mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0)};
	close(fd);
	if(data == MAP_FAILED) {
		Log::logger(Log::LogLevel::Error, "Failed to map keymap: {}", strerror(errno));
		return;
	}
	stop_repeat();
	xkb_kb_state.reset();
	xkb_map.reset(xkb_keymap_new_from_string(xkb_ctx.get(),
		static_cast<const char*>(data),
		XKB_KEYMAP_FORMAT_TEXT_V1,
		XKB_KEYMAP_COMPILE_NO_FLAGS));
	munmap(data, size);
	if(xkb_map)
		xkb_kb_state.reset(xkb_state_new(xkb_map.get()));
	if(!xkb_kb_state)
		Log::logger(Log::LogLevel::Error, "Failed to compile keymap, keyboard input disabled");
}

void keyboard_enter(void*, wl_keyboard*, uint32_t, wl_surface* entered_surface, wl_array*) {
	if(!find_output(entered_surface))
		return;
	is_keyboard_focused = true;
	if(exchange(is_grabbing_keyboard, false))
		has_pending_redraw = true;
}

void keyboard_leave(void*, wl_keyboard*, uint32_t, wl_surface* left_surface) {
	// A null surface was destroyed under the focus, with its monitor.
	if(!left_surface || find_output(left_surface))
		release_keyboard_focus();
}

void keyboard_key(void*, wl_keyboard*, uint32_t, uint32_t, uint32_t key, uint32_t state) {
	if(!is_keyboard_focused || !xkb_kb_state)
		return;
	// Wayland sends evdev codes; XKB keycodes are offset by 8.
	const uint32_t code{key + 8};
	if(state != WL_KEYBOARD_KEY_STATE_PRESSED) {
		if(code == repeat_key)
			stop_repeat();
		return;
	}
	stop_repeat();
	if(repeat_rate > 0 && xkb_keymap_key_repeats(xkb_map.get(), code)) {
		repeat_key   = code;
		repeat_timer = Timer::push(chrono::milliseconds{repeat_delay}, on_repeat, 0.f);
	}
	emit_key(code, false);
}

void keyboard_modifiers(void*,
	wl_keyboard*,
	uint32_t,
	uint32_t depressed,
	uint32_t latched,
	uint32_t locked,
	uint32_t group) {
	if(xkb_kb_state)
		xkb_state_update_mask(xkb_kb_state.get(), depressed, latched, locked, 0, 0, group);
}

void keyboard_repeat_info(void*, wl_keyboard*, int32_t rate, int32_t delay) {
	repeat_rate  = max(rate, 0);
	repeat_delay = max(delay, 0);
	if(repeat_rate == 0)
		stop_repeat();
}

constexpr wl_keyboard_listener k_keyboard_listener{
	.keymap      = keyboard_keymap,
	.enter       = keyboard_enter,
	.leave       = keyboard_leave,
	.key         = keyboard_key,
	.modifiers   = keyboard_modifiers,
	.repeat_info = keyboard_repeat_info,
};

void flush_interactivity(Output& o) {
	uint32_t mode{ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE};
	if(is_keyboard_focusable && keyboard_on == &o) {
		mode = is_grabbing_keyboard
			? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE
			: ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND;
	}
	if(exchange(o.keyboard_sent, mode) != mode)
		zwlr_layer_surface_v1_set_keyboard_interactivity(o.layer.get(), mode);
}

void seat_capabilities(void*, wl_seat* current_seat, uint32_t capabilities) {
	const bool has_pointer{(capabilities & WL_SEAT_CAPABILITY_POINTER) != 0};

	if(has_pointer && !pointer) {
		pointer.reset(wl_seat_get_pointer(current_seat));

		if(!pointer) {
			Log::fatal("Failed to create Wayland pointer");
		}

		if(wl_pointer_add_listener(pointer.get(), &k_pointer_listener, nullptr) == -1) {
			Log::fatal("Failed to add Wayland pointer listener");
		}
		has_pointer_frames = wl_pointer_get_version(pointer.get()) >= WL_POINTER_FRAME_SINCE_VERSION;
	} else if(!has_pointer && pointer) {
		release_pointer_focus();
		pointer.reset();
	}

	const bool has_keyboard{(capabilities & WL_SEAT_CAPABILITY_KEYBOARD) != 0};

	if(has_keyboard && !keyboard) {
		if(!xkb_ctx)
			xkb_ctx.reset(xkb_context_new(XKB_CONTEXT_NO_FLAGS));
		if(!xkb_ctx) {
			Log::logger(Log::LogLevel::Error, "Failed to create XKB context, keyboard input disabled");
			return;
		}
		keyboard.reset(wl_seat_get_keyboard(current_seat));
		if(!keyboard) {
			Log::fatal("Failed to create Wayland keyboard");
		}
		if(wl_keyboard_add_listener(keyboard.get(), &k_keyboard_listener, nullptr) == -1) {
			Log::fatal("Failed to add Wayland keyboard listener");
		}
	} else if(!has_keyboard && keyboard) {
		release_keyboard_focus();
		keyboard.reset();
		xkb_kb_state.reset();
		xkb_map.reset();
	}
}

void seat_name(void*, wl_seat*, const char*) {
}

constexpr wl_seat_listener k_seat_listener{
	.capabilities = seat_capabilities,
	.name         = seat_name,
};

void registry_global(void*, wl_registry* registry, uint32_t name, const char* interface, uint32_t version) {
	const string_view interface_name{interface};

	if(interface_name == wl_compositor_interface.name) {
		compositor.reset(
			static_cast<wl_compositor*>(wl_registry_bind(registry, name, &wl_compositor_interface, min(version, 4u))));
	} else if(interface_name == zwlr_layer_shell_v1_interface.name) {
		layer_shell.reset(static_cast<zwlr_layer_shell_v1*>(
			wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, min(version, 4u))));
	} else if(interface_name == wp_fractional_scale_manager_v1_interface.name) {
		fractional_scale_manager.reset(static_cast<wp_fractional_scale_manager_v1*>(
			wl_registry_bind(registry, name, &wp_fractional_scale_manager_v1_interface, min(version, 1u))));

		if(!fractional_scale_manager) {
			Log::fatal("Failed to bind fractional scale manager");
		}
		Log::logger(Log::LogLevel::Debug, "Fractional scale manager bound successfully");
	} else if(interface_name == wp_viewporter_interface.name) {
		viewporter.reset(
			static_cast<wp_viewporter*>(wl_registry_bind(registry, name, &wp_viewporter_interface, min(version, 1u))));

		if(!viewporter) {
			Log::fatal("Failed to bind viewporter");
		}
		Log::logger(Log::LogLevel::Debug, "Viewporter bound successfully");
	} else if(interface_name == ext_background_effect_manager_v1_interface.name) {
		effect_manager.reset(static_cast<ext_background_effect_manager_v1*>(
			wl_registry_bind(registry, name, &ext_background_effect_manager_v1_interface, min(version, 1u))));

		if(!effect_manager) {
			Log::logger(Log::LogLevel::Error, "Failed to bind background effect manager, blur disabled");
			return;
		}
		if(ext_background_effect_manager_v1_add_listener(effect_manager.get(), &k_effect_manager_listener, nullptr) ==
			-1) {
			Log::logger(Log::LogLevel::Error, "Failed to add background effect manager listener, blur disabled");
			effect_manager.reset();
			return;
		}
		Log::logger(Log::LogLevel::Debug, "Background effect manager bound successfully");
	} else if(interface_name == hyprland_ctm_control_manager_v1_interface.name) {
		// Bound only while it is used: one client at a time may hold it.
		ctm_global  = name;
		ctm_version = min(version, 2u);
	} else if(interface_name == wl_seat_interface.name) {
		seat.reset(static_cast<wl_seat*>(wl_registry_bind(registry, name, &wl_seat_interface, min(version, 7u))));

		if(!seat) {
			Log::fatal("Failed to bind Wayland seat");
		}

		if(wl_seat_add_listener(seat.get(), &k_seat_listener, nullptr) == -1) {
			Log::fatal("Failed to add Wayland seat listener");
		}
	} else if(interface_name == wl_output_interface.name) {
		monitors.push_back({.global = name, .output = {}});
		monitors.back().output.reset(static_cast<wl_output*>(wl_registry_bind(registry, name, &wl_output_interface, 1u)));
		has_monitor_change = true;
	}
}

void registry_remove(void*, wl_registry*, uint32_t id) {
	if(erase_if(monitors, [id](const Monitor& m) { return m.global == id; }) == 0)
		return;
	for(const auto& o : outputs)
		if(o->global == id)
			o->is_closed = true;
	has_monitor_change = true;
}

constexpr wl_registry_listener k_registry_listener{
	.global        = registry_global,
	.global_remove = registry_remove,
};

// The nearest size from `v` up that is a whole, and for the width even, number of physical pixels.
uint32_t fit_extent(uint32_t v, bool is_even) {
	for(uint32_t c{v}; c < v + 240; ++c) {
		const float physical{static_cast<float>(c) * surface_scale};
		const float rounded{round(physical)};
		if(abs(physical - rounded) < 1e-3f && (!is_even || static_cast<uint32_t>(rounded) % 2 == 0)) {
			return c;
		}
	}
	return v;
}

void apply_viewport(const Output& o) {
	if(!o.viewport)
		return;
	wl_surface_set_buffer_scale(o.surface.get(), 1);
	wp_viewport_set_destination(o.viewport.get(), static_cast<int>(surface_width), static_cast<int>(surface_height));
}

// Runs at start and when a monitor or its scale changes, never while the island animates.
void update_scale() {
	float scale{0.f};
	if(viewporter && fractional_scale_manager)
		for(const auto& o : outputs)
			scale = max(scale, o->preferred_scale);
	if(scale <= 0.f)
		scale = 1.f;
	if(scale == surface_scale && surface_width != 0)
		return;
	surface_scale  = scale;
	surface_width  = fit_extent(wanted_width, true);
	surface_height = fit_extent(wanted_height, false);
	buffer_width   = static_cast<uint32_t>(lround(static_cast<float>(surface_width) * scale));
	buffer_height  = static_cast<uint32_t>(lround(static_cast<float>(surface_height) * scale));
	for(const auto& o : outputs) {
		zwlr_layer_surface_v1_set_size(o->layer.get(), surface_width, surface_height);
		apply_viewport(*o);
		if(o->window)
			GpuSurface::resize(*o->window, buffer_width, buffer_height);
	}
	has_pending_redraw = true;
	Log::logger(Log::LogLevel::Debug, "Surface {}*{} at scale {:.3f}", surface_width, surface_height, surface_scale);
}

void preferred_scale(void* data, wp_fractional_scale_v1*, uint32_t scale) {
	static_cast<Output*>(data)->preferred_scale = static_cast<float>(scale) / 120.0f;
	update_scale();
}

constexpr wp_fractional_scale_v1_listener k_fractional_scale_listener{
	.preferred_scale = preferred_scale,
};

void layer_surface_configure(void* data, zwlr_layer_surface_v1* layer, uint32_t serial, uint32_t, uint32_t) {
	auto& o{*static_cast<Output*>(data)};
	zwlr_layer_surface_v1_ack_configure(layer, serial);
	if(o.window)
		return;
	apply_viewport(o);
	o.window           = GpuSurface::create_window(display.get(), o.surface.get(), buffer_width, buffer_height);
	has_pending_redraw = true;
}

void layer_surface_closed(void* data, zwlr_layer_surface_v1*) {
	static_cast<Output*>(data)->is_closed = true;
	has_monitor_change                    = true;
}

constexpr zwlr_layer_surface_v1_listener k_layer_surface_listener{
	.configure = layer_surface_configure,
	.closed    = layer_surface_closed,
};

void add_output(uint32_t global, wl_output* monitor) {
	auto  owned{make_unique<Output>()};
	auto& o{*owned};
	o.global = global;
	o.surface.reset(wl_compositor_create_surface(compositor.get()));
	if(!o.surface)
		Log::fatal("Failed to create surface");

	if(fractional_scale_manager) {
		o.fractional_scale.reset(
			wp_fractional_scale_manager_v1_get_fractional_scale(fractional_scale_manager.get(), o.surface.get()));
		if(!o.fractional_scale ||
			wp_fractional_scale_v1_add_listener(o.fractional_scale.get(), &k_fractional_scale_listener, &o) == -1)
			Log::fatal("Failed to create fractional scale object");
	}
	if(viewporter) {
		o.viewport.reset(wp_viewporter_get_viewport(viewporter.get(), o.surface.get()));
		if(!o.viewport)
			Log::fatal("Failed to create viewport");
	}
	if(effect_manager) {
		o.effect.reset(ext_background_effect_manager_v1_get_background_effect(effect_manager.get(), o.surface.get()));
		if(!o.effect)
			Log::logger(Log::LogLevel::Error, "Failed to create background effect object, blur disabled");
	}

	o.layer.reset(zwlr_layer_shell_v1_get_layer_surface(layer_shell.get(),
		o.surface.get(),
		monitor,
		ZWLR_LAYER_SHELL_V1_LAYER_TOP,
		Wayland::k_layer_namespace.data()));
	if(!o.layer || zwlr_layer_surface_v1_add_listener(o.layer.get(), &k_layer_surface_listener, &o) == -1)
		Log::fatal("Failed to create layer surface");

	outputs.push_back(std::move(owned));
	if(surface_width == 0)
		update_scale();
	zwlr_layer_surface_v1_set_anchor(o.layer.get(), ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP);
	zwlr_layer_surface_v1_set_size(o.layer.get(), surface_width, surface_height);
	flush_zone(o);
	flush_input(o);
	wl_surface_commit(o.surface.get());
}

void drop_closed_outputs() {
	for(auto it{outputs.begin()}; it != outputs.end();) {
		Output* const o{it->get()};
		if(!o->is_closed) {
			++it;
			continue;
		}
		if(pointer_on == o)
			release_pointer_focus();
		if(keyboard_on == o) {
			keyboard_on = nullptr;
			release_keyboard_focus();
		}
		it = outputs.erase(it);
	}
}

// Brings the surfaces in line with the monitors that exist.
void apply_warmth();

void sync_outputs() {
	has_monitor_change = false;
	if(warmth_now > 0.f)
		apply_warmth(); // a new monitor starts neutral
	drop_closed_outputs();
	if(should_cover_all) {
		for(const auto& o : outputs)
			o->is_closed = o->global == 0;
		drop_closed_outputs();
		for(const Monitor& m : monitors)
			if(ranges::none_of(outputs, [&m](const auto& o) { return o->global == m.global; }))
				add_output(m.global, m.output.get());
	} else if(!outputs.empty()) {
		// Keep the one in use; the others go.
		Output* const kept{pointer_on ? pointer_on : outputs.front().get()};
		for(const auto& o : outputs)
			o->is_closed = o.get() != kept;
		drop_closed_outputs();
	} else if(!monitors.empty()) {
		add_output(0, nullptr);
	}
	update_scale();
	has_pending_redraw = true;
}

void apply_warmth() {
	if(ctm_global == 0)
		return;
	if(warmth_now <= 0.f) {
		ctm_manager.reset(); // puts every monitor back
		is_ctm_blocked = false;
		return;
	}
	if(!ctm_manager) {
		ctm_manager.reset(static_cast<hyprland_ctm_control_manager_v1*>(
			wl_registry_bind(registry.get(), ctm_global, &hyprland_ctm_control_manager_v1_interface, ctm_version)));
		if(!ctm_manager)
			return;
		hyprland_ctm_control_manager_v1_add_listener(ctm_manager.get(), &k_ctm_listener, nullptr);
	}
	if(is_ctm_blocked)
		return;
	const auto cut = [](float share) { return wl_fixed_from_double(1. - static_cast<double>(share * warmth_now)); };
	for(const Monitor& m : monitors)
		hyprland_ctm_control_manager_v1_set_ctm_for_output(ctm_manager.get(), m.output.get(),
			wl_fixed_from_int(1), 0, 0,
			0, cut(k_warm_green_cut), 0,
			0, 0, cut(k_warm_blue_cut));
	hyprland_ctm_control_manager_v1_commit(ctm_manager.get());
}

// A hidden surface gets no frame callbacks; do not freeze the animations over it.
bool is_ready(const Output& o) {
	constexpr auto k_frame_timeout{chrono::milliseconds{250}};
	return o.window && (!o.frame_callback || chrono::steady_clock::now() - o.frame_requested > k_frame_timeout);
}

}

namespace Wayland {

void init(uint16_t width, uint16_t height, int32_t zone, bool is_on_all_monitors) {
	wanted_width     = width;
	wanted_height    = height;
	exclusive_zone   = zone;
	should_cover_all = is_on_all_monitors;

	// 1. Establish Wayland Connection & Registry
	display.reset(wl_display_connect(nullptr));
	if(!display) {
		Log::fatal("Failed to connect Wayland");
	}

	registry.reset(wl_display_get_registry(display.get()));

	if(!registry) {
		Log::fatal("Failed to get registry");
	}

	if(wl_registry_add_listener(registry.get(), &k_registry_listener, nullptr) == -1) {
		Log::fatal("Failed to add Wayland registry listener");
	}
	if(wl_display_roundtrip(display.get()) == -1) {
		Log::fatal("Wayland roundtrip failed");
	}

	if(wl_display_roundtrip(display.get()) == -1) {
		Log::fatal("Wayland roundtrip failed");
	}

	if(!compositor) {
		Log::fatal("No compositor found");
	}

	if(!layer_shell) {
		Log::fatal("No layer shell found");
	}

	// 2. One surface per monitor. The first one also brings up the graphics device, so wait for it.
	sync_outputs();
	while(ranges::none_of(outputs, [](const auto& o) { return o->window != nullptr; })) {
		if(wl_display_dispatch(display.get()) == -1) {
			Log::fatal("Failed to wait for initial layer surface configure");
		}
		if(has_monitor_change)
			sync_outputs();
	}

	wayland_fd = wl_display_get_fd(display.get());
}

bool has_ready_output() {
	// With no monitor attached there is nothing to wait for, and the animations should still come to rest.
	return outputs.empty() || ranges::any_of(outputs, [](const auto& o) { return is_ready(*o); });
}

void invalidate() {
	for(const auto& o : outputs)
		o->needs_frame = true;
}

bool begin_output() {
	const auto it{ranges::find_if(outputs, [](const auto& o) { return o->needs_frame && is_ready(*o); })};
	current = it == outputs.end() ? nullptr : it->get();
	if(current)
		current->needs_frame = false;
	return current != nullptr;
}

GpuSurface::Window& get_window() {
	return *current->window;
}

void swap_buffer() {
	Output& o{*current};
	flush_blur(o);
	flush_input(o);
	flush_zone(o);
	flush_interactivity(o);
	// Must precede the swap to be part of its commit.
	o.frame_callback.reset(wl_surface_frame(o.surface.get()));
	wl_callback_add_listener(o.frame_callback.get(), &k_frame_listener, &o);
	o.frame_requested = chrono::steady_clock::now();

	// Only where the island was or is has changed; the rest of the surface is empty.
	const auto to_buffer = [](int v) { return static_cast<float>(v) * surface_scale; };
	const auto from{exchange(o.drawn, island_rect)};
	const int  left{static_cast<int>(floor(to_buffer(min(from.x, island_rect.x))))};
	const int  top{static_cast<int>(floor(to_buffer(min(from.y, island_rect.y))))};
	const int  right{static_cast<int>(ceil(to_buffer(max(from.x + from.width, island_rect.x + island_rect.width))))};
	const int  bottom{static_cast<int>(ceil(to_buffer(max(from.y + from.height, island_rect.y + island_rect.height))))};
	const int  x{clamp(left, 0, static_cast<int>(buffer_width) - 1)};
	const int  y{clamp(top, 0, static_cast<int>(buffer_height) - 1)};
	const GpuSurface::Damage damage{x,
		y,
		clamp(right, x + 1, static_cast<int>(buffer_width)) - x,
		clamp(bottom, y + 1, static_cast<int>(buffer_height)) - y};

	if(!GpuSurface::present(*o.window, damage)) {
		// Nothing was committed, so the callback would never fire; draw again instead.
		o.frame_callback.reset();
		o.needs_frame      = true;
		has_pending_redraw = true;
	}
}

array<uint32_t, 2> get_surface_size() {
	return {surface_width, surface_height};
}

array<uint32_t, 2> get_buffer_size() {
	return {buffer_width, buffer_height};
}

float get_scale() {
	return surface_scale;
}

void set_exclusive_zone(int32_t zone) {
	if(exchange(exclusive_zone, zone) != zone)
		has_pending_redraw = true;
}

void set_all_monitors(bool is_on_all) {
	if(exchange(should_cover_all, is_on_all) != is_on_all)
		sync_outputs();
}

void set_input_area(float x, float y, float width, float height) {
	const int left{static_cast<int>(floor(x))};
	const int top{static_cast<int>(floor(y))};
	input_rect = {left, top, static_cast<int>(ceil(x + width)) - left, static_cast<int>(ceil(y + height)) - top};
}

void grab_input() {
	if(!pointer_on)
		return;
	// Hyprland ends a press when the pointer leaves the input area; a quick flick is out before the next frame.
	wl_surface_set_input_region(pointer_on->surface.get(), nullptr);
	wl_surface_commit(pointer_on->surface.get());
	pointer_on->input_sent = {-1, -1, -1, -1};
}

void set_island_area(float x, float y, float width, float height) {
	// One pixel more on each side for the antialiased edge.
	const int left{static_cast<int>(floor(x)) - 1};
	const int top{static_cast<int>(floor(y)) - 1};
	island_rect = {left, top, static_cast<int>(ceil(x + width)) + 1 - left, static_cast<int>(ceil(y + height)) + 1 - top};
}

void set_blur(bool is_enabled) {
	if(is_enabled && !has_blur_warned && (!effect_manager || !is_blur_capable)) {
		has_blur_warned = true;
		Log::logger(Log::LogLevel::Warning,
			"Compositor does not support blur via ext-background-effect-v1; background blur is disabled");
	}
	is_blur_enabled = is_enabled;
}

void set_blur_shaped(bool is_shaped) {
	if(exchange(is_blur_shaped, is_shaped) != is_shaped)
		has_pending_redraw = true;
}

void set_blur_shape(float x, float y, float width, float height, float radius) {
	blur_shape = {x, y, width, height, radius};
}

void set_pointer_callbacks(const PointerCallbacks& callbacks) {
	pointer_callbacks = callbacks;
}

void set_keyboard_callbacks(const KeyboardCallbacks& callbacks) {
	keyboard_callbacks = callbacks;
}

void set_keyboard_focusable(bool is_focusable) {
	if(is_focusable == is_keyboard_focusable)
		return;
	if(is_focusable && zwlr_layer_shell_v1_get_version(layer_shell.get()) <
		ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND_SINCE_VERSION) {
		Log::logger(Log::LogLevel::Warning, "Compositor lacks layer-shell v4, keyboard input is unavailable");
		return;
	}
	is_keyboard_focusable = is_focusable;
	is_grabbing_keyboard  = is_focusable;
	if(is_focusable)
		keyboard_on = pointer_on ? pointer_on : outputs.empty() ? nullptr : outputs.front().get();
	has_pending_redraw = true;
}

void handle_events(short revents) {
	if(revents & (POLLERR | POLLHUP | POLLNVAL)) {
		wl_display_cancel_read(display.get());
		Log::fatal("Wayland fd poll error: {}", revents);
	}

	if(revents & POLLIN) {
		if(wl_display_read_events(display.get()) == -1) {
			Log::fatal("wl_display_read_events failed: {}", strerror(errno));
		}
	} else {
		wl_display_cancel_read(display.get());
	}

	if(revents & POLLOUT) {
		if(wl_display_flush(display.get()) == -1 && errno != EAGAIN) {
			Log::fatal("wl_display_flush failed: {}", strerror(errno));
		}
	}

	if(wl_display_dispatch_pending(display.get()) == -1) {
		Log::fatal("wl_display_dispatch_pending failed");
	}
	if(has_monitor_change)
		sync_outputs();
}

short prepare_events() {
	while(wl_display_prepare_read(display.get()) == -1) {
		if(wl_display_dispatch_pending(display.get()) == -1) {
			Log::fatal("wl_display_dispatch_pending failed");
		}
	}
	short events{POLLIN};

	if(wl_display_flush(display.get()) == -1) {
		if(errno == EAGAIN) {
			events |= POLLOUT;
		} else {
			wl_display_cancel_read(display.get());
			Log::fatal("wl_display_flush failed: {}", strerror(errno));
		}
	}

	return events;
}

int get_wayland_fd() {
	return wayland_fd;
}

wl_display* get_display() {
	return display.get();
}

void cancel_events() {
	wl_display_cancel_read(display.get());
}

void shutdown() {
	if(!display) {
		return;
	}

	ctm_manager.reset();
	outputs.clear();
	current = pointer_on = keyboard_on = nullptr;
	GpuSurface::shutdown();
}

bool can_set_warmth() {
	return ctm_global != 0;
}

void set_warmth(float warmth) {
	warmth_now = clamp(warmth, 0.f, 1.f);
	apply_warmth();
}

bool has_pending_work(bool is_animating) {
	return has_pending_redraw || has_monitor_change || ranges::any_of(outputs,
		[is_animating](const auto& o) { return (is_animating || o->needs_frame) && is_ready(*o); });
}

bool get_wayland_redraw() {
	return exchange(has_pending_redraw, false);
}

}
