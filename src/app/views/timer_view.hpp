#pragma once

#include <cstdint>

#include "scene/context.hpp"
#include "utils/struct.hpp"

// The page with the timer and the stopwatch.
namespace TimerView {

inline constexpr float k_width{372.f};
inline constexpr float k_height{160.f};
inline constexpr float k_radius{36.f};

enum class Tab : uint8_t {
	Timer,
	Stopwatch,
};

struct Fonts {
	FontHandle title_{};
	FontHandle body_{};
	FontHandle caption_{};
};

/// @brief Chooses the tab the page shows now or the next time it opens.
void select(Tab tab);

/// @brief Returns the tab the page shows.
[[nodiscard]] Tab get_tab();

/// @brief Builds the page.
void start(Object::Context& ctx, Object::Handle page, const Fonts& fonts);

/// @brief Destroys the page. Running timers go on.
void stop();

}
