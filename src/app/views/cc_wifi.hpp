#pragma once

#include "app/views/control_center.hpp"
#include "app/views/panel.hpp"
#include "scene/context.hpp"

namespace CcWifi {

inline constexpr float k_width{Panel::k_width};
inline constexpr float k_height{420.f};
inline constexpr float k_radius{Panel::k_radius};

/// @brief Builds the Wi-Fi page into `page` and starts the Wi-Fi backend; `on_back` returns to the control center.
void start(Object::Context& ctx, Object::Handle page, ControlCenter::Fonts fonts, void (*on_back)());

/// @brief Destroys the page and stops the Wi-Fi backend.
void stop();

}
