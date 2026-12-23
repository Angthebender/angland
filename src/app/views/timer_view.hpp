#pragma once

#include <cstdint>

#include "scene/context.hpp"
#include "utils/struct.hpp"

// The page with the timer and the stopwatch, and the alert of a timer that is over.
namespace TimerView {

inline constexpr float k_width{372.f};
inline constexpr float k_radius{36.f};

/// @brief What the alert adds to the height of another open panel.
inline constexpr float k_banner_height{56.f};

enum class Tab : uint8_t {
	Timer,
	Stopwatch,
};

struct Fonts {
	FontHandle title_{};
	FontHandle body_{};
	FontHandle caption_{};
};

/// @brief Connects the running timers to the ball, the page, the alert and the chime.
void init();

/// @brief Stops the timers and the chime.
void shutdown();

/// @brief Chooses the tab the page shows now or the next time it opens.
void select(Tab tab);

/// @brief Returns the tab the page shows.
[[nodiscard]] Tab get_tab();

/// @brief Returns the height of what the page shows.
[[nodiscard]] float get_height();

/// @brief Returns true while a timer that is over waits for an answer.
[[nodiscard]] bool is_alerting();

/// @brief Builds the page.
void start(Object::Context& ctx, Object::Handle page, const Fonts& fonts);

/// @brief Fades the page out. Running timers go on.
void stop();

/// @brief Moves the numbers of the wheels to where their springs are; call every frame before the layout.
void follow();

/// @brief Builds the alert as a row at `y` of another open panel.
void start_banner(Object::Context& ctx, Object::Handle panel, float y, float width, const Fonts& fonts);

/// @brief Fades that row out.
void stop_banner();

}
