#pragma once

#include "app/views/panel.hpp"
#include "scene/context.hpp"
#include "utils/struct.hpp"

// The weather now and in the next hours, opened from Control Center, from Glance or with `angland weather`.
namespace WeatherView {

inline constexpr float k_width{Panel::k_width};
inline constexpr float k_radius{Panel::k_radius};

struct Fonts {
	FontHandle title_{};
	FontHandle body_{};
	FontHandle caption_{};
};

/// @brief Returns the page height; without a forecast there is only a line of text.
[[nodiscard]] float get_height();

/// @brief Builds the page; `on_back` runs for the back button.
void start(Object::Context& ctx, Object::Handle page, const Fonts& fonts, void (*on_back)());

/// @brief Shows the weather as it is known now; does nothing while the page is closed.
void refresh();

/// @brief Destroys the page.
void stop();

}
