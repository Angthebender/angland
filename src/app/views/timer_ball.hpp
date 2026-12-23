#pragma once

#include <chrono>
#include <optional>

#include "scene/context.hpp"
#include "utils/struct.hpp"

// What the drop shows while it rests beside the pill: a running timer or stopwatch, in a circle of 38 px.
namespace TimerBall {

struct Clock {
	std::chrono::seconds time_{}; // what is left or has passed
	float                progress_{}; // what is left of a timer, in [0, 1]
	bool                 is_paused_{};
	bool                 is_stopwatch_{};

	bool operator==(const Clock&) const = default;
};

/// @brief Builds the content in `parent`.
void init(Object::Context& ctx, Object::Handle parent, FontHandle font);

/// @brief Shows `clock`, or with nullopt keeps the last one for its way out. Returns true if one appeared or left.
bool set_clock(const std::optional<Clock>& clock);

/// @brief Returns true while there is something to show.
[[nodiscard]] bool has_clock();

/// @brief Returns true if that is the stopwatch.
[[nodiscard]] bool is_stopwatch();

}
