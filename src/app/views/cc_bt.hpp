#pragma once

#include "app/views/control_center.hpp"
#include "app/views/panel.hpp"
#include "scene/context.hpp"

namespace CcBT {

inline constexpr float k_width{Panel::k_width};
inline constexpr float k_radius{Panel::k_radius};

/// @brief Returns the height of what the page shows; before it shows anything, that of the last time.
[[nodiscard]] float get_height();

/// @brief Builds the Bluetooth page into `page` and starts the Bluetooth backend; `on_back` returns to the control
/// center.
void start(Object::Context& ctx, Object::Handle page, ControlCenter::Fonts fonts, void (*on_back)());

/// @brief Destroys the page and stops the Bluetooth backend. A pairing goes on; what it asks opens the page again.
void stop();

}
