#pragma once

#include <optional>
#include <string>

#include "scene/context.hpp"
#include "utils/struct.hpp"

// The small signs at the right end of the collapsed pill: a running timer, the camera and the microphone.
namespace StatusItems {

/// @brief A running timer or stopwatch: a ring that empties, or a small stopwatch, next to the time.
struct Clock {
	std::string text_{};     // what is left or has passed, e.g. "4:05"
	float       progress_{}; // ring, in [0, 1]
	bool        is_paused_{};
	bool        is_stopwatch_{};

	bool operator==(const Clock&) const = default;
};

/// @brief What apps do with the camera and the microphone.
struct Privacy {
	bool is_camera_on_{};
	bool is_mic_on_{};
	bool is_mic_muted_{};

	bool operator==(const Privacy&) const = default;
};

/// @brief Registers the context, the font and what to run when the width changed or the clock was clicked.
void init(Object::Context& ctx, FontHandle font, void (*on_resize)(), void (*on_clock_clicked)());

/// @brief Shows, updates or with nullopt removes the running clock.
void set_clock(std::optional<Clock> clock);

/// @brief Shows what is in use.
void set_privacy(const Privacy& privacy);

/// @brief Returns the width the signs add to the pill, 0 without any.
[[nodiscard]] float get_width();

/// @brief Builds the signs as the last child of the collapsed page's row.
void start(Object::Handle row);

/// @brief Destroys the signs.
void stop();

}
