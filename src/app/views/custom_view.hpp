#pragma once

#include <optional>
#include <string>

#include "scene/context.hpp"
#include "utils/struct.hpp"

// Collapsed page, called Glance in what people see, with the date and time, CPU, memory, battery, volume,
// weather, workspaces, the focused window and the music.
namespace CustomView {

/// @brief Builds the page inside `page`, a zero-width group whose x is the page center, and starts refreshing.
/// Readings refresh together, every `custom_interval` seconds from the settings; workspaces and the focused
/// window follow the window manager. `on_resize` runs whenever a refresh changes the width.
void start(Object::Context& ctx, Object::Handle page, FontHandle font, void (*on_resize)());

/// @brief Stops refreshing and destroys the page's nodes.
void stop();

/// @brief Shows the weather as it is known now; does nothing without that item.
void refresh_weather();

/// @brief Shows which workspaces have something new; does nothing without that item.
void refresh_workspaces();

/// @brief Shows the music while there is a player, with its new cover if that changed; does nothing without that item.
void refresh_music(bool has_new_cover);

/// @brief Moves the bars to the current sound, or lets them rest and stops listening.
bool update_bars(bool is_active);

/// @brief Returns true if the music is one of the page's items.
[[nodiscard]] bool has_music();

/// @brief Returns true while the page shows the weather.
[[nodiscard]] bool has_weather();

/// @brief Shows what the plugins say now.
void refresh_plugins();

/// @brief Returns the plugin at `x`, or an empty string.
[[nodiscard]] std::string get_plugin_at(float x);

/// @brief Returns the page that belongs to what is shown at `x`: the weather, the activity, the sound, or Control Center for
/// the brightness.
[[nodiscard]] std::optional<StateType> get_page_at(float x);

/// @brief Returns true if the brightness is shown at `x`.
[[nodiscard]] bool is_on_brightness(float x);

/// @brief Returns true between start and stop.
[[nodiscard]] bool is_alive();

/// @brief Returns the island width the page needs; keeps the last measured width after stop.
[[nodiscard]] float get_width();

}
