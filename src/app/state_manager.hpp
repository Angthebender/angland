#pragma once

#include "backend/wayland.hpp"
#include "scene/context.hpp"
#include "utils/struct.hpp"

namespace StateManager {

/// @brief Font handles used by the island views.
struct Resources {
	FontHandle main_font_{};
	FontHandle title_{};
	FontHandle artist_{};
	FontHandle time_{};
	FontHandle label_{};
};

/// @brief Initializes the scene, background and views.
void init(const Resources& resources);

/// @brief Shows the island for the first time.
void start();

/// @brief Tells the Wayland surfaces where the island is: pointer input, blur and repaint area.
/// Also moves the drop by `dt_ms`. Call every frame after animations/events and right before drawing.
void sync_surface(float dt_ms);

/// @brief Stops the active view and switches to the given state.
void switch_state(StateType state);

/// @brief Springs to the size of the active page again after its content changed.
void refresh_size();

/// @brief Lets the timer page out of the pill, or grows the ball into it; closes what else was open.
void open_timer();

/// @brief Takes the page back: to a ball beside the pill while something is timed, else into the pill.
void close_timer();

/// @brief Returns true while the page hangs under the pill.
[[nodiscard]] bool is_timer_open();

/// @brief Sends the drop to where the timers, the page and the pill want it now.
void refresh_timer();

/// @brief Slides the island out of the screen and frees its space until show().
void hide();

/// @brief Brings a hidden island back down, or switches a visible one to `state`.
void show(StateType state);

/// @brief Moves the island to another monitor, where it takes over from the pill that rests there. What was open closes.
void move_to(uint32_t output);

/// @brief Moves it to the monitor in use, if the compositor tells which one that is.
void follow_focus();

/// @brief The same for what may as well be seen elsewhere: a monitor with a fullscreen window is left alone if there is
/// another one.
void avoid_fullscreen();

/// @brief Makes way for a fullscreen window, or comes back: to a free monitor, else out of the screen.
void refresh_cover();

/// @brief Returns true while the island is away only because of a fullscreen window.
[[nodiscard]] bool is_put_away();

/// @brief Returns true while it shows more than a resting page, so that the pointer on another monitor must not take it.
[[nodiscard]] bool is_busy();

/// @brief Shows the timer's alert: under the pill, also one that was hidden, or inside an open panel.
void raise_alert();

/// @brief Opens the pill for a notification, and brings a hidden island back for as long as it takes.
void show_notice(bool is_critical);

/// @brief The last notification is gone.
void end_notice();

/// @brief Returns to what the island showed before the alert.
void end_alert();

/// @brief Returns true while the user keeps the island hidden.
[[nodiscard]] bool is_hidden();

/// @brief Returns the page the island collapses to.
[[nodiscard]] StateType get_resting_state();

/// @brief Makes `page` the one the island collapses to and shows it, unless a panel is open or the island is hidden.
void set_resting_state(StateType page);

/// @brief Switches the pill between the clock and Glance, the custom page. Always shows the pill.
void toggle_glance();

/// @brief Applies changed settings; `should_rebuild` also rebuilds the resting page.
void apply_config(bool should_rebuild);

/// @brief Reserves space again after the compositor's window gaps changed.
void refresh_zone();

/// @brief Handles a key pressed while the island has keyboard focus.
void handle_key(const Wayland::KeyEvent& event);

/// @brief Stops the active view and destroys the root.
void stop();

/// @brief Returns the shared scene context.
[[nodiscard]] Object::Context& get_context();

}
