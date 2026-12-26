#pragma once

#include "app/views/panel.hpp"
#include "scene/context.hpp"

// The power page: black screen, sleep, hibernate, restart and shut down, as one row of round buttons.
namespace PowerView {

inline constexpr float k_width{Panel::k_width};
inline constexpr float k_height{110.f};
inline constexpr float k_radius{Panel::k_radius};

/// @brief Builds the page; `on_leave` closes it once something was done.
void start(Object::Context& ctx, Object::Handle page, FontHandle caption, void (*on_leave)());

/// @brief Destroys the page. A screen that is black stays so.
void stop();

/// @brief Turns the monitors off, as if the first button was pressed; the page has to be open.
void darken();

}
