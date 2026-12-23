#pragma once

#include "scene/context.hpp"
#include "utils/struct.hpp"

// A month at a glance, opened from the date in Control Center.
namespace CalendarView {

inline constexpr float k_width{372.f};
inline constexpr float k_radius{36.f};

struct Fonts {
	FontHandle title_{};
	FontHandle body_{};
	FontHandle caption_{};
};

/// @brief Returns the page height; it follows the number of weeks in the month.
[[nodiscard]] float get_height();

/// @brief Builds the page; `on_back` runs for the back button.
void start(Object::Context& ctx, Object::Handle page, const Fonts& fonts, void (*on_back)());

/// @brief Destroys the page.
void stop();

}
