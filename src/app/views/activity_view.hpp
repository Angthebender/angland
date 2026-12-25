#pragma once

#include "app/views/panel.hpp"
#include "scene/context.hpp"

// The Activity page: how busy the processor is, how full the memory is, and which programs cause it.
namespace ActivityView {

inline constexpr float k_width{Panel::k_width};
inline constexpr float k_height{432.f};
inline constexpr float k_radius{Panel::k_radius};

struct Fonts {
	FontHandle title_{};
	FontHandle label_{};
	FontHandle body_{};
	FontHandle caption_{};
};

/// @brief Builds the page and starts reading; `on_back` runs for the back button.
void start(Object::Context& ctx, Object::Handle page, const Fonts& fonts, void (*on_back)());

/// @brief Destroys the page and stops reading.
void stop();

}
