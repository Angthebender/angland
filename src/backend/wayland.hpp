#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "utils/liquid.hpp"
#include "utils/struct.hpp"

struct wl_display;

namespace GpuSurface {
struct Window;
}

// The Wayland backend owns the layer-shell surface; GpuSurface owns the graphics-API side.

namespace Wayland {

/// @brief Layer-shell namespace of the island surface, which compositor rules match on.
inline constexpr std::string_view k_layer_namespace{"angland"};

/// @brief Connects Wayland and puts one transparent `width` x `height` surface at the top center of every monitor,
/// or of the one the compositor picks. The size is fixed: the island moves inside it.
/// @param zone Space reserved for the island, from the screen edge.
void init(uint16_t width, uint16_t height, int32_t zone, bool is_on_all_monitors);

/// @brief Returns the logical surface size in pixels, the same on every monitor.
std::array<uint32_t, 2> get_surface_size();

/// @brief Returns the GPU buffer size in pixels, the same on every monitor.
std::array<uint32_t, 2> get_buffer_size();

/// @brief Returns the scale everything is drawn at: that of the sharpest monitor.
float get_scale();

/// @brief Returns true if at least one monitor can take a new frame.
bool has_ready_output();

/// @brief Marks the monitors with the live island as out of date after the scene changed.
void invalidate();

// One monitor has the live island; the others show a pill of their own, which the caller draws. Mirrored, all of them
// show the live one. Monitors are named by their registry number, never 0.
/// @brief Shows the live island on every monitor, or on one.
void set_mirrored(bool is_mirrored);

/// @brief Returns every monitor with a surface.
[[nodiscard]] std::vector<uint32_t> get_outputs();

/// @brief Returns whether all monitors show the live island.
[[nodiscard]] bool is_mirroring();

/// @brief Lifts the live island above fullscreen windows, or puts it back below them; takes effect with the next frame.
void set_above_fullscreen(bool is_above);

/// @brief Returns the monitor with the live island; 0 without a monitor.
[[nodiscard]] uint32_t get_active_output();

/// @brief Moves the live island to a monitor; returns false if it is there already or there is no such monitor.
bool activate(uint32_t output);

/// @brief Finds a monitor by its connector, "DP-1"; 0 if there is none or the compositor does not name them.
[[nodiscard]] uint32_t find_output(std::string_view name);

/// @brief Returns the monitors that show a pill of their own.
[[nodiscard]] std::vector<uint32_t> get_idle_outputs();

/// @brief Tells where such a pill is and where it takes the pointer, and marks its monitor as out of date.
void set_idle_pill(uint32_t output, const Liquid::Shape& pill, const Frame& input, bool is_moving);

/// @brief Tells if the live island is animating, so that its monitor sets the pace.
void set_moving(bool is_moving);

// Monitors refresh at their own rates, so each is redrawn when it is ready, not when the scene steps.
/// @brief Selects the next monitor that is out of date and ready; returns false when none is left.
bool begin_output();

/// @brief Returns the monitor chosen by begin_output().
[[nodiscard]] uint32_t get_current_output();

/// @brief Returns true if that one shows the live island.
[[nodiscard]] bool is_current_live();

/// @brief Returns the drawable of the monitor chosen by begin_output().
GpuSurface::Window& get_window();

/// @brief Presents the frame drawn for the chosen monitor, with any pending surface state.
void swap_buffer();

/// @brief Changes the reserved space, applied with the next frame.
void set_exclusive_zone(int32_t zone);

/// @brief Shows the island on every monitor or only on the one in use.
void set_all_monitors(bool is_on_all);

/// @brief Sets the parts of the surface that take pointer input; the rest is click-through.
void set_input_areas(std::span<const Frame> areas);

/// @brief Takes the input of the whole surface under the pointer at once, until the next frame sets the area again.
void grab_input();

/// @brief Tells where the island is drawn, so the compositor repaints only that.
void set_island_area(float x, float y, float width, float height);

/// @brief Shows the text bar instead of the arrow, until the pointer leaves the surface. Does nothing if unsupported.
void set_text_pointer(bool is_text);

/// @brief Enables or disables background blur, warning once if unsupported.
void set_blur(bool is_enabled);

/// @brief Clips blur to the shape's bounding box only, for a compositor that already follows the surface's alpha.
void set_blur_shaped(bool is_shaped);

/// @brief Sets what to blur behind, in surface coordinates: the island, and the drop beside it if there is one.
void set_blur_shape(const Liquid::Pair& shape);

/// @brief Button reported to pointer callbacks.
enum class PointerButton : uint8_t {
	Left,
	Right,
	Middle,
	Other,
};

// Pointer input in surface coordinates. Motion is coalesced per wl_pointer.frame and always
// flushed before a button, so `button` sees the position it happened at. Scrolling is summed per frame;
// dy is in pixels, positive towards the end of the content.
/// @brief Callbacks for pointer input; null members are ignored.
struct PointerCallbacks {
	void (*motion_)(float x, float y, float center_x){};
	void (*button_)(PointerButton button, bool is_pressed){};
	void (*scroll_)(float dy){};
	void (*leave_)(){};
	// Also when it is pressed on a monitor without the live island, which gets no other callback.
	void (*enter_)(uint32_t output, bool is_pressed){};
};

/// @brief Registers pointer input callbacks.
void set_pointer_callbacks(const PointerCallbacks& callbacks);

/// @brief Stands for the card's surface where a monitor is named, as in set_idle_pill().
inline constexpr uint32_t k_card{0xFFFF'FFFF};

/// @brief Puts a second surface at the top right of a monitor, or keeps the one that is there. It is
/// drawn like the pill of an idle monitor.
void open_card(uint32_t output, bool is_above_fullscreen);

/// @brief Takes that surface away; not while it is drawn.
void close_card();

/// @brief Sets who gets the pointer over the card; the enter callback is not used.
void set_card_callbacks(const PointerCallbacks& callbacks);

/// @brief Modifier flags held during a key event.
enum class KeyModifier : uint8_t {
	None  = 0,
	Shift = 1 << 0,
	Ctrl  = 1 << 1,
	Alt   = 1 << 2,
	Super = 1 << 3,
};

/// @brief A key press or auto-repeat, translated with the active keymap.
struct KeyEvent {
	uint32_t         keysym{};
	uint8_t          modifiers{}; // KeyModifier flags
	std::string_view text;        // printable UTF-8 the key types; empty for control keys
	bool             is_repeat{};
};

/// @brief Callbacks for keyboard input while the island has keyboard focus; null members are ignored.
struct KeyboardCallbacks {
	void (*key)(const KeyEvent& event){};
	void (*leave)(){};
};

/// @brief Registers keyboard input callbacks.
void set_keyboard_callbacks(const KeyboardCallbacks& callbacks);

/// @brief Takes keyboard focus now and lets the user move it away, or gives it up; applied with the next frame.
void set_keyboard_focusable(bool is_focusable);

/// @brief Returns true if the compositor offers color control (Hyprland does).
[[nodiscard]] bool can_set_warmth();

/// @brief Warms the colors of every monitor; 0 is neutral, 1 the warmest.
void set_warmth(float warmth);

/// @brief Darkens the picture of every monitor, for one without a backlight to turn down; 1 is untouched. It never goes
/// black, and ends with the island. Needs the same color control as set_warmth().
void set_dimming(float brightness);

/// @brief Returns true if prepare_events() already took in something to act on, so waiting for the fd would miss it.
[[nodiscard]] bool has_pending_work(bool is_animating);

/// @brief Returns and clears the pending redraw flag.
bool get_wayland_redraw();

/// @brief Returns the Wayland connection fd to poll.
int get_wayland_fd();

/// @brief Returns the Wayland connection, or nullptr before init.
wl_display* get_display();

/// @brief Destroys every surface and the graphics device.
void shutdown();

/// @brief Prepares event dispatch; returns poll events to wait for.
short prepare_events();

/// @brief Handles poll results for the Wayland fd.
void handle_events(short revents);

/// @brief Cancels a pending read after poll error.
void cancel_events();

}
