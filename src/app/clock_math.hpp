#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

// Time arithmetic, formatting and parsing of the timer and the stopwatch. No clock is read here, so all of it can be
// tested. A point in time is the time since boot, suspend included.
namespace ClockMath {

using Duration = std::chrono::nanoseconds;

/// @brief The longest countdown.
inline constexpr std::chrono::seconds k_longest{std::chrono::hours{24}};

/// @brief The time something has been running, not counting its pauses.
struct Span {
	Duration                banked_{}; // from before the last pause
	std::optional<Duration> since_{};  // set while it runs

	/// @brief Returns true while time is being added.
	[[nodiscard]] bool is_running() const { return since_.has_value(); }

	/// @brief Returns the time counted up to `now`.
	[[nodiscard]] Duration get_elapsed(Duration now) const;

	/// @brief Counts on from `now`; does nothing while it runs.
	void start(Duration now);

	/// @brief Keeps what was counted up to `now`.
	void pause(Duration now);
};

/// @brief Returns the seconds a countdown shows for what is left: 0 only once it is over.
[[nodiscard]] std::chrono::seconds to_shown_left(Duration left);

/// @brief Returns how long the seconds of a countdown stay as they are.
[[nodiscard]] Duration get_until_tick_down(Duration left);

/// @brief Returns how long the seconds of a stopwatch stay as they are.
[[nodiscard]] Duration get_until_tick_up(Duration elapsed);

/// @brief Formats like "4:05" or "1:04:05".
[[nodiscard]] std::string format_clock(std::chrono::seconds time);

/// @brief Formats in at most four characters: "4:05", from ten minutes on "25m", from a hundred on "2h".
[[nodiscard]] std::string format_short(std::chrono::seconds time, bool should_round_up);

/// @brief Formats like "4:05.27" or "1:04:05.27".
[[nodiscard]] std::string format_hundredths(Duration time);

/// @brief Formats a length in words, like "5 min", "1 h 30 min" or "45 s".
[[nodiscard]] std::string format_length(std::chrono::seconds length);

/// @brief Reads "5m", "1h30m", "90s" or "10", which means minutes. Nullopt unless it is 1 s to 24 h and nothing else.
[[nodiscard]] std::optional<std::chrono::seconds> parse_length(std::string_view text);

}
