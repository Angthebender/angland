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
/// Call every frame after animations/events and right before drawing.
void sync_surface();

/// @brief Stops the active view and switches to the given state.
void switch_state(StateType state);

/// @brief Springs to the size of the active page again after its content changed.
void refresh_size();

/// @brief Slides the island out of the screen and frees its space until show().
void hide();

/// @brief Brings a hidden island back down, or switches a visible one to `state`.
void show(StateType state);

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
