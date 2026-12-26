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
#include <span>
#include <string>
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
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

#include "backend/timer.hpp"
#include "ext-background-effect-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "hyprland-ctm-control-v1-client-protocol.h"
#include "gpu/gpu_surface.hpp"
#include "utils/log.hpp"
#include "cursor-shape-v1-client-protocol.h"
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
unique_ptr<wp_cursor_shape_manager_v1, DeleteWayland<wp_cursor_shape_manager_v1_destroy> > shape_manager{nullptr};
unique_ptr<wp_cursor_shape_device_v1, DeleteWayland<wp_cursor_shape_device_v1_destroy> > pointer_shape{nullptr};
uint32_t enter_serial{}; // of the pointer, which each new shape has to name
unique_ptr<wl_keyboard, DeleteWayland<wl_keyboard_release> > keyboard{nullptr};
// Declared context → keymap → state so static destruction releases them in reverse.
unique_ptr<xkb_context, DeleteWayland<xkb_context_unref> > xkb_ctx{nullptr};
unique_ptr<xkb_keymap, DeleteWayland<xkb_keymap_unref> > xkb_map{nullptr};
unique_ptr<xkb_state, DeleteWayland<xkb_state_unref> > xkb_kb_state{nullptr};
// Only there from the first dead key on until the keyboard goes: the table is large.
unique_ptr<xkb_compose_state, DeleteWayland<xkb_compose_state_unref> > compose{nullptr};
unique_ptr<ext_background_effect_manager_v1, DeleteWayland<ext_background_effect_manager_v1_destroy> > effect_manager{
	nullptr};

struct SurfaceRect {
	int32_t x{}, y{}, width{}, height{};
	bool    operator==(const SurfaceRect&) const = default;
};

// What an island takes in and leaves on its surface.
struct Area {
	vector<Liquid::Box> input{};
	SurfaceRect         island{};
	Liquid::Pair        blur{};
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
	bool                                  is_moving{}; // its own pill is; see shows_live()
	Area                                  own{};       // of the pill it shows while the live island is elsewhere

	// What the compositor was last told, so only changes are sent.
	vector<Liquid::Box>        blur_sent{};
	bool                       has_sent_blur{};
	vector<Liquid::Box>        input_sent{};
	bool                       has_sent_input{};
	SurfaceRect                drawn{}; // where the island was in the last frame
	int32_t                    zone_sent{-1};
	uint32_t                   layer_sent{ZWLR_LAYER_SHELL_V1_LAYER_TOP};
	uint32_t                   keyboard_sent{ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE};
};

struct Monitor {
	uint32_t                                                global{};
	unique_ptr<wl_output, DeleteWayland<wl_output_destroy> > output{};
	string                                                  name{}; // "DP-1"; empty if the compositor does not tell
};

vector<Monitor>             monitors{};
vector<unique_ptr<Output> > outputs{};
Output*                     current{};      // the one being drawn
Output*                     pointer_on{};   // the one under the pointer
Output*                     keyboard_on{};  // the one asking for or holding keyboard focus
Output*                     active{};       // the one with the live island, unless all of them mirror it
bool                        is_mirrored{};
bool                        is_live_moving{};
bool                        should_cover_all{true};
bool                        has_monitor_change{};

unique_ptr<hyprland_ctm_control_manager_v1, DeleteWayland<hyprland_ctm_control_manager_v1_destroy> > ctm_manager{};
uint32_t        ctm_global{};
uint32_t        ctm_version{};
bool            is_ctm_blocked{};
float           warmth_now{};
float           dimming_now{1.f};
constexpr float k_darkest{.2f}; // of the signal, a few percent of the light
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
Area        live{};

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

bool is_card(const Output& o) {
	return o.global == Wayland::k_card;
}

bool shows_live(const Output& o) {
	return !is_card(o) && (is_mirrored || active == &o);
}

const Area& area_of(const Output& o) {
	return shows_live(o) ? live : o.own;
}

int wayland_fd{-1};

Wayland::PointerCallbacks pointer_callbacks{};
Wayland::PointerCallbacks card_callbacks{};

/// @brief Returns who gets the pointer over a surface; nullptr where only a small pill is.
const Wayland::PointerCallbacks* get_pointer_target(const Output& o) {
	return is_card(o) ? &card_callbacks : shows_live(o) ? &pointer_callbacks : nullptr;
}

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

bool                       is_blur_capable{false};
bool                       is_blur_enabled{false};
bool                       has_blur_warned{false};
bool                       is_blur_shaped{false};
vector<Liquid::Box>        blur_scratch{};

void ctm_blocked(void*, hyprland_ctm_control_manager_v1*) {
	Log::logger(Log::LogLevel::Warning, "Another program controls the screen colors, Night Mode and dimming have no effect");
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

void build_blur_boxes(const Liquid::Pair& shape, vector<Liquid::Box>& out) {
	// Most compositors clip blur to whole logical pixels without looking at alpha: keep every strip inside the curve,
	// since blur past the drawn edge shows far more than an unblurred rim inside it.
	if(!is_blur_shaped) {
		Liquid::get_boxes(shape, out);
		return;
	}
	out.clear();
	const float neck{shape.blend_ * .25f};
	for(const Liquid::Shape& s : {shape.first_, shape.second_}) {
		if(!(s.width_ > 0.f) || !(s.height_ > 0.f))
			continue;
		const int left{static_cast<int>(floor(s.x_ - neck))};
		const int top{static_cast<int>(floor(s.y_ - neck))};
		out.push_back({left,
			top,
			static_cast<int>(ceil(s.x_ + s.width_ + neck)) - left,
			static_cast<int>(ceil(s.y_ + s.height_ + neck)) - top});
	}
}

void flush_blur(Output& o) {
	if(!o.effect || !is_blur_capable)
		return;

	if(is_blur_enabled)
		build_blur_boxes(area_of(o).blur, blur_scratch);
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
	const vector<Liquid::Box>& boxes{area_of(o).input};
	if(o.has_sent_input && o.input_sent == boxes)
		return;
	wl_region* region{wl_compositor_create_region(compositor.get())};
	if(!region)
		return;
	for(const auto& [x, y, w, h] : boxes)
		wl_region_add(region, x, y, w, h);
	wl_surface_set_input_region(o.surface.get(), region);
	wl_region_destroy(region);
	o.input_sent     = boxes;
	o.has_sent_input = true;
}

void flush_zone(Output& o) {
	if(!is_card(o) && exchange(o.zone_sent, exclusive_zone) != exclusive_zone)
		zwlr_layer_surface_v1_set_exclusive_zone(o.layer.get(), exclusive_zone);
}

void flush_pointer_motion() {
	const auto* const target{pointer_on ? get_pointer_target(*pointer_on) : &pointer_callbacks};
	if(!target)
		return; // kept for when the island comes there
	if(exchange(is_pointer_motion_pending, false) && target->motion_) {
		target->motion_(pointer_x, pointer_y, static_cast<float>(surface_width) * .5f);
	}
}

void flush_pointer_scroll() {
	if(const float dy{exchange(pending_scroll, 0.f)};
		dy != 0.f && pointer_on)
		if(const auto* const target{get_pointer_target(*pointer_on)}; target && target->scroll_)
			target->scroll_(dy);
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
	const Output* const left{exchange(pointer_on, nullptr)};
	if(!left)
		return;
	is_pointer_motion_pending = false;
	pending_scroll            = 0.f;
	if(const auto& callbacks{is_card(*left) ? card_callbacks : pointer_callbacks}; callbacks.leave_)
		callbacks.leave_();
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

// Without a shape of its own a surface keeps the last one: the text bar or the resize arrow of the window below.
void show_pointer(wp_cursor_shape_device_v1_shape shape) {
	if(!shape_manager || !pointer)
		return;
	if(!pointer_shape)
		pointer_shape.reset(wp_cursor_shape_manager_v1_get_pointer(shape_manager.get(), pointer.get()));
	if(pointer_shape)
		wp_cursor_shape_device_v1_set_shape(pointer_shape.get(), enter_serial, shape);
}

void pointer_enter(void*,
	wl_pointer*,
	uint32_t    serial,
	wl_surface* entered_surface,
	wl_fixed_t  surface_x,
	wl_fixed_t  surface_y) {
	enter_serial = serial;
	show_pointer(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
	pointer_on = find_output(entered_surface);
	if(!pointer_on)
		return;
	if(!is_card(*pointer_on) && pointer_callbacks.enter_)
		pointer_callbacks.enter_(pointer_on->global, false);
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

	const bool is_pressed{state == WL_POINTER_BUTTON_STATE_PRESSED};
	if(is_pressed && !get_pointer_target(*pointer_on) && pointer_callbacks.enter_)
		pointer_callbacks.enter_(pointer_on->global, true);

	// The press must be hit-tested at the position it happened at.
	flush_pointer_motion();

	if(const auto* const target{get_pointer_target(*pointer_on)}; target && target->button_)
		target->button_(to_pointer_button(button), is_pressed);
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

const char* get_locale() {
	for(const char* const name : {"LC_ALL", "LC_CTYPE", "LANG"})
		if(const char* const value{getenv(name)}; value && *value)
			return value;
	return "C";
}

bool starts_compose(xkb_keysym_t sym) {
	return sym == XKB_KEY_Multi_key || (sym >= XKB_KEY_dead_grave && sym <= XKB_KEY_dead_longsolidusoverlay);
}

/// @brief Collects "´" and "e" into "é". Returns true while the key is only a part of something.
bool feed_compose(xkb_keysym_t& sym, string& text) {
	if(!compose) {
		if(!starts_compose(sym))
			return false;
		xkb_compose_table* const table{xkb_compose_table_new_from_locale(xkb_ctx.get(), get_locale(), XKB_COMPOSE_COMPILE_NO_FLAGS)};
		if(!table)
			return false;
		compose.reset(xkb_compose_state_new(table, XKB_COMPOSE_STATE_NO_FLAGS));
		xkb_compose_table_unref(table);
		if(!compose)
			return false;
	}
	if(xkb_compose_state_feed(compose.get(), sym) == XKB_COMPOSE_FEED_IGNORED)
		return false;
	switch(xkb_compose_state_get_status(compose.get())) {
		case XKB_COMPOSE_COMPOSING:
			return true;
		case XKB_COMPOSE_CANCELLED:
			xkb_compose_state_reset(compose.get());
			return true;
		case XKB_COMPOSE_COMPOSED: {
			array<char, 64> utf8{};
			const int       length{xkb_compose_state_get_utf8(compose.get(), utf8.data(), utf8.size())};
			text.assign(utf8.data(), static_cast<size_t>(clamp(length, 0, static_cast<int>(utf8.size()) - 1)));
			sym = xkb_compose_state_get_one_sym(compose.get());
			xkb_compose_state_reset(compose.get());
			return false;
		}
		case XKB_COMPOSE_NOTHING:
			break;
	}
	return false;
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
	xkb_keysym_t sym{xkb_state_key_get_one_sym(xkb_kb_state.get(), code)};
	string       composed{};
	if(!is_repeat && feed_compose(sym, composed))
		return;
	if(!composed.empty())
		text = composed;
	keyboard_callbacks.key({
		.keysym    = sym,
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
	compose.reset();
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
		pointer_shape.reset();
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

void output_name(void* data, wl_output*, const char* name) {
	// The vector moves its entries around, so they are found by their number.
	const auto global{static_cast<uint32_t>(reinterpret_cast<uintptr_t>(data))};
	if(const auto it{ranges::find(monitors, global, &Monitor::global)}; it != monitors.end())
		it->name = name;
}

constexpr wl_output_listener k_output_listener{
	.geometry = [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
	.mode = [](void*, wl_output*, uint32_t, int32_t, int32_t, int32_t) {},
	.done = [](void*, wl_output*) {},
	.scale = [](void*, wl_output*, int32_t) {},
	.name = output_name,
	.description = [](void*, wl_output*, const char*) {},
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
	} else if(interface_name == wp_cursor_shape_manager_v1_interface.name) {
		shape_manager.reset(static_cast<wp_cursor_shape_manager_v1*>(
			wl_registry_bind(registry, name, &wp_cursor_shape_manager_v1_interface, 1u)));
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
		monitors.push_back({.global = name, .output = {}, .name = {}});
		wl_output* const output{static_cast<wl_output*>(wl_registry_bind(registry, name, &wl_output_interface, min(version, 4u)))};
		monitors.back().output.reset(output);
		wl_output_add_listener(output, &k_output_listener, reinterpret_cast<void*>(static_cast<uintptr_t>(name)));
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

void add_output(uint32_t global, wl_output* monitor, uint32_t layer = ZWLR_LAYER_SHELL_V1_LAYER_TOP) {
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
		layer,
		Wayland::k_layer_namespace.data()));
	if(!o.layer || zwlr_layer_surface_v1_add_listener(o.layer.get(), &k_layer_surface_listener, &o) == -1)
		Log::fatal("Failed to create layer surface");

	o.layer_sent = layer;
	outputs.push_back(std::move(owned));
	if(surface_width == 0)
		update_scale();
	uint32_t anchor{ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP};
	if(is_card(o)) {
		anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
		zwlr_layer_surface_v1_set_exclusive_zone(o.layer.get(), -1); // as high as the pill, not below its space
	}
	zwlr_layer_surface_v1_set_anchor(o.layer.get(), anchor);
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
		if(active == o)
			active = nullptr;
		it = outputs.erase(it);
	}
}

// Brings the surfaces in line with the monitors that exist.
void apply_colors();

void sync_outputs() {
	has_monitor_change = false;
	if(ctm_manager)
		apply_colors(); // a new monitor starts neutral
	for(const auto& o : outputs)
		o->is_closed |= is_card(*o); // it is opened again where the island is then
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
		Output* const kept{active ? active : pointer_on ? pointer_on : outputs.front().get()};
		for(const auto& o : outputs)
			o->is_closed = o.get() != kept;
		drop_closed_outputs();
	} else if(!monitors.empty()) {
		add_output(0, nullptr);
	}
	if(!active && !outputs.empty()) {
		active              = pointer_on ? pointer_on : outputs.front().get();
		active->needs_frame = true;
	}
	update_scale();
	has_pending_redraw = true;
}

void apply_colors() {
	if(ctm_global == 0)
		return;
	if(warmth_now <= 0.f && dimming_now >= 1.f) {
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
	const float light{k_darkest + (1.f - k_darkest) * dimming_now};
	const auto  cut = [light](float share) { return wl_fixed_from_double(static_cast<double>(light * (1.f - share * warmth_now))); };
	for(const Monitor& m : monitors)
		hyprland_ctm_control_manager_v1_set_ctm_for_output(ctm_manager.get(), m.output.get(),
			cut(0.f), 0, 0,
			0, cut(k_warm_green_cut), 0,
			0, 0, cut(k_warm_blue_cut));
	hyprland_ctm_control_manager_v1_commit(ctm_manager.get());
}

Output* find_by_global(uint32_t global) {
	const auto it{ranges::find_if(outputs, [global](const auto& o) { return o->global == global; })};
	return it == outputs.end() ? nullptr : it->get();
}

SurfaceRect to_rect(float x, float y, float width, float height) {
	// One pixel more on each side for the antialiased edge.
	const int left{static_cast<int>(floor(x)) - 1};
	const int top{static_cast<int>(floor(y)) - 1};
	return {left, top, static_cast<int>(ceil(x + width)) + 1 - left, static_cast<int>(ceil(y + height)) + 1 - top};
}

vector<Liquid::Box> to_boxes(span<const Frame> areas) {
	vector<Liquid::Box> boxes{};
	for(const Frame& f : areas) {
		const int left{static_cast<int>(floor(f.x_))};
		const int top{static_cast<int>(floor(f.y_))};
		const int width{static_cast<int>(ceil(f.x_ + f.width_)) - left};
		const int height{static_cast<int>(ceil(f.y_ + f.height_)) - top};
		if(width > 0 && height > 0)
			boxes.push_back({left, top, width, height});
	}
	return boxes;
}

// The monitors an animation runs on set its pace; one at rest is always ready and would let it run free.
bool is_moving(const Output& o) {
	return shows_live(o) ? is_live_moving : o.is_moving;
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
	if(outputs.empty())
		return true;
	const bool has_moving{ranges::any_of(outputs, [](const auto& o) { return is_moving(*o); })};
	return ranges::any_of(outputs, [&](const auto& o) { return (!has_moving || is_moving(*o)) && is_ready(*o); });
}

void invalidate() {
	for(const auto& o : outputs)
		if(shows_live(*o))
			o->needs_frame = true;
}

void set_moving(bool is_moving) {
	is_live_moving = is_moving;
}

void set_mirrored(bool arg_is_mirrored) {
	if(exchange(is_mirrored, arg_is_mirrored) == arg_is_mirrored)
		return;
	for(const auto& o : outputs)
		o->needs_frame = true;
	has_pending_redraw = true;
}

vector<uint32_t> get_outputs() {
	vector<uint32_t> out{};
	for(const auto& o : outputs)
		if(!is_card(*o))
			out.push_back(o->global);
	return out;
}

bool is_mirroring() {
	return is_mirrored;
}

void set_above_fullscreen(bool is_above) {
	for(const auto& o : outputs) {
		if(is_card(*o))
			continue;
		const uint32_t layer{is_above && shows_live(*o) ? ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY : ZWLR_LAYER_SHELL_V1_LAYER_TOP};
		if(o->layer_sent == layer ||
			zwlr_layer_surface_v1_get_version(o->layer.get()) < ZWLR_LAYER_SURFACE_V1_SET_LAYER_SINCE_VERSION)
			continue;
		o->layer_sent = layer;
		zwlr_layer_surface_v1_set_layer(o->layer.get(), layer);
		o->needs_frame = true;
	}
}

uint32_t get_active_output() {
	return active ? active->global : 0;
}

uint32_t find_output(string_view name) {
	const auto it{ranges::find(monitors, name, &Monitor::name)};
	return it == monitors.end() || name.empty() ? 0 : it->global;
}

vector<uint32_t> get_idle_outputs() {
	vector<uint32_t> out{};
	for(const auto& o : outputs)
		if(!shows_live(*o) && !is_card(*o))
			out.push_back(o->global);
	return out;
}

bool activate(uint32_t output) {
	Output* const next{find_by_global(output)};
	if(!next || next == active)
		return false;
	for(Output* const o : {active, next})
		if(o)
			o->needs_frame = true;
	active = next;
	if(is_keyboard_focusable) {
		keyboard_on          = next;
		is_grabbing_keyboard = true;
	}
	if(pointer_on == next)
		is_pointer_motion_pending = true;
	has_pending_redraw = true;
	return true;
}

void set_idle_pill(uint32_t output, const Liquid::Shape& pill, const Frame& input, bool is_moving) {
	Output* const o{find_by_global(output)};
	if(!o)
		return;
	o->own.island = to_rect(pill.x_, pill.y_, pill.width_, pill.height_);
	o->own.blur   = {.first_ = pill, .second_ = {}, .blend_ = 0.f};
	o->own.input  = to_boxes(span{&input, 1});
	o->is_moving  = is_moving;
	o->needs_frame = true;
}

uint32_t get_current_output() {
	return current->global;
}

bool is_current_live() {
	return shows_live(*current);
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
	const SurfaceRect& now{area_of(o).island};
	const auto from{exchange(o.drawn, now)};
	const int  left{static_cast<int>(floor(to_buffer(min(from.x, now.x))))};
	const int  top{static_cast<int>(floor(to_buffer(min(from.y, now.y))))};
	const int  right{static_cast<int>(ceil(to_buffer(max(from.x + from.width, now.x + now.width))))};
	const int  bottom{static_cast<int>(ceil(to_buffer(max(from.y + from.height, now.y + now.height))))};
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

void set_input_areas(span<const Frame> areas) {
	live.input = to_boxes(areas);
}

void grab_input() {
	if(!pointer_on)
		return;
	// Hyprland ends a press when the pointer leaves the input area; a quick flick is out before the next frame.
	wl_surface_set_input_region(pointer_on->surface.get(), nullptr);
	wl_surface_commit(pointer_on->surface.get());
	pointer_on->has_sent_input = false;
}

void set_island_area(float x, float y, float width, float height) {
	live.island = to_rect(x, y, width, height);
}

void set_text_pointer(bool is_text) {
	if(pointer_on)
		show_pointer(is_text ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT : WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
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

void set_blur_shape(const Liquid::Pair& shape) {
	live.blur = shape;
}

void open_card(uint32_t output, bool is_above_fullscreen) {
	const uint32_t layer{is_above_fullscreen ? ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY : ZWLR_LAYER_SHELL_V1_LAYER_TOP};
	Output*        card{find_by_global(k_card)};
	if(!card) {
		const auto it{ranges::find(monitors, output, &Monitor::global)};
		add_output(k_card, it == monitors.end() ? nullptr : it->output.get(), layer);
		card = outputs.back().get();
	}
	if(card->layer_sent != layer &&
		zwlr_layer_surface_v1_get_version(card->layer.get()) >= ZWLR_LAYER_SURFACE_V1_SET_LAYER_SINCE_VERSION) {
		card->layer_sent = layer;
		zwlr_layer_surface_v1_set_layer(card->layer.get(), layer);
		wl_surface_commit(card->surface.get());
	}
}

void close_card() {
	Output* const card{find_by_global(k_card)};
	if(!card)
		return;
	card->is_closed = true;
	drop_closed_outputs();
}

void set_card_callbacks(const PointerCallbacks& callbacks) {
	card_callbacks = callbacks;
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
		keyboard_on = is_mirrored && pointer_on ? pointer_on : active;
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
	current = pointer_on = keyboard_on = active = nullptr;
	GpuSurface::shutdown();
}

bool can_set_warmth() {
	return ctm_global != 0;
}

void set_warmth(float warmth) {
	warmth_now = clamp(warmth, 0.f, 1.f);
	apply_colors();
}

void set_dimming(float brightness) {
	dimming_now = clamp(brightness, 0.f, 1.f);
	apply_colors();
}

bool has_pending_work(bool is_animating) {
	return has_pending_redraw || has_monitor_change || ranges::any_of(outputs,
		[is_animating](const auto& o) { return ((is_animating && is_moving(*o)) || o->needs_frame) && is_ready(*o); });
}

bool get_wayland_redraw() {
	return exchange(has_pending_redraw, false);
}

}
