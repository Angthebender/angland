#pragma once

#include "scene/context.hpp"
#include "utils/struct.hpp"

// Collapsed page, called Glance in what people see, with CPU, memory and battery readings, workspaces and the focused window.
namespace CustomView {

/// @brief Builds the page inside `page`, a zero-width group whose x is the page center, and starts refreshing.
/// Readings refresh together, every `custom_interval` seconds from the settings; workspaces and the focused
/// window follow the window manager. `on_resize` runs whenever a refresh changes the width.
void start(Object::Context& ctx, Object::Handle page, FontHandle font, void (*on_resize)());

/// @brief Stops refreshing and destroys the page's nodes.
void stop();

/// @brief Shows the weather as it is known now; does nothing without that item.
void refresh_weather();

/// @brief Returns true while the page shows the weather.
[[nodiscard]] bool has_weather();

/// @brief Returns true if the weather is at this x of the surface.
[[nodiscard]] bool is_weather_at(float x);

/// @brief Returns true between start and stop.
[[nodiscard]] bool is_alive();

/// @brief Returns the island width the page needs; keeps the last measured width after stop.
[[nodiscard]] float get_width();

}
