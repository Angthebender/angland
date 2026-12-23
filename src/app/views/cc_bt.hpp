#pragma once

#include "app/views/control_center.hpp"
#include "app/views/panel.hpp"
#include "scene/context.hpp"

namespace CcBT {

inline constexpr float k_width{Panel::k_width};
inline constexpr float k_height{392.f};
inline constexpr float k_radius{Panel::k_radius};

/// @brief Builds the Bluetooth page into `page` and starts the Bluetooth backend; `on_back` returns to the control
/// center.
void start(Object::Context& ctx, Object::Handle page, ControlCenter::Fonts fonts, void (*on_back)());

/// @brief Destroys the page and stops the Bluetooth backend.
void stop();

}
