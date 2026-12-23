#pragma once

#include <chrono>

// The arithmetic of a month page, kept apart from drawing so it can be tested.
namespace Month {

/// @brief Where the days of a month sit in a grid of seven columns.
struct Grid {
	unsigned leading_{}; // empty cells before the 1st
	unsigned days_{};
	unsigned weeks_{};

	bool operator==(const Grid&) const = default;
};

/// @brief Lays out a month whose weeks start on `first`.
[[nodiscard]] constexpr Grid make_grid(std::chrono::year_month month, std::chrono::weekday first) {
	const auto     leading{static_cast<unsigned>((std::chrono::weekday{month / 1} - first).count())};
	const unsigned days{static_cast<unsigned>((month / std::chrono::last).day())};
	return {.leading_ = leading, .days_ = days, .weeks_ = (leading + days + 6) / 7};
}

/// @brief Turns the C library's week description into a weekday: `origin` is a date (YYYYMMDD) that falls on day 1,
/// `first` is the day a week starts on, counted from there. Falls back to Monday (ISO 8601).
[[nodiscard]] constexpr std::chrono::weekday to_first_weekday(int origin, int first) {
	using namespace std::chrono;
	const year_month_day date{year{origin / 10000} / (origin / 100 % 100) / (origin % 100)};
	if(origin <= 0 || !date.ok() || first < 1 || first > 7)
		return Monday;
	return weekday{date} + days{first - 1};
}

}
