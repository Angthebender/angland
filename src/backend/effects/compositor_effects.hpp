#pragma once

#include <string_view>

// Compositor-specific extras on top of ext-background-effect, which can only clip blur to whole logical pixels.
// A backend tells its compositor to follow the surface's alpha instead, so the blur edge matches the drawn shape.

namespace CompositorEffects {

/// @brief Starts the backend of the detected compositor, if there is one, and applies the blur shape.
/// @param tint_alpha Alpha of the island background; pixels well below it are left unblurred.
void start(float tint_alpha);

/// @brief Applies the blur shape again for another tint.
void set_tint(float tint_alpha);

/// @brief Returns the gap in logical pixels the compositor adds between reserved space and windows, 0 if unknown.
[[nodiscard]] int get_window_gap();

/// @brief Returns the connector of the monitor in use, "DP-1", or nothing if unknown. Valid until the next process().
[[nodiscard]] std::string_view get_focused_monitor();

/// @brief Adds someone who hears of every event of the compositor: "workspacev2" and "3,name". Hyprland only.
void add_event_listener(void (*listener)(std::string_view name, std::string_view data));

/// @brief Removes a listener; no-op if it is not registered.
void remove_event_listener(void (*listener)(std::string_view name, std::string_view data));

/// @brief Closes the connection and frees its memory; rules already sent stay until the compositor reloads.
void stop();

/// @brief Returns the fd to poll for compositor events, or -1.
[[nodiscard]] int get_fd();

/// @brief Handles poll results for get_fd(); reapplies the rules when the compositor dropped them.
/// Returns true if the compositor reloaded its config, so the window gap may have changed.
bool process();

}
