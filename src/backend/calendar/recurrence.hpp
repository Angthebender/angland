#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <stop_token>
#include <string_view>
#include <vector>

// Repeating dates of RFC 5545, in wall-clock time. Knows no time zones and no events.
namespace Recurrence {

/// @brief How often a rule repeats.
enum class Frequency : uint8_t {
	Daily,
	Weekly,
	Monthly,
	Yearly,
};

/// @brief One entry of BYDAY: a weekday, or the n-th one of the month or year; negative counts from the end.
struct WeekdayRule {
	std::chrono::weekday day_{};
	int                  nth_{}; // 0 for every one
};

/// @brief A parsed RRULE.
struct Rule {
	Frequency                                 frequency_{};
	int                                       interval_{1};
	std::optional<size_t>                     count_{};
	std::optional<std::chrono::local_seconds> until_{};
	bool                                      is_until_utc_{};
	std::vector<WeekdayRule>                  by_day_{};
	std::vector<int>                          by_month_day_{};
	std::vector<unsigned>                     by_month_{};
	std::vector<int>                          by_position_{};
	std::chrono::weekday                      week_start_{std::chrono::Monday};
};

/// @brief Work that may still be spent. Rules come from strangers, so nothing may run without a limit.
struct Budget {
	size_t          left_{};
	std::stop_token stop_{};

	/// @brief Takes `steps`; returns false when nothing is left or the work is no longer wanted.
	[[nodiscard]] bool take(size_t steps = 1) {
		if(left_ < steps || stop_.stop_requested()) {
			left_ = 0;
			return false;
		}
		left_ -= steps;
		return true;
	}
};

/// @brief Parses the value of an RRULE; nullopt if it is broken or uses parts that are not supported.
[[nodiscard]] std::optional<Rule> parse(std::string_view text);

/// @brief Reads "20261223" or "20261223T100000"; a 'Z' at the end is left to the caller.
[[nodiscard]] std::optional<std::chrono::local_seconds> parse_time(std::string_view text);

/// @brief Calls `visit` with the dates of `rule` that may matter between two days, in order. `start` is always the
/// first date and counts as such. UNTIL in UTC is left to `visit`, which ends the walk by returning false.
void walk(const Rule&                                      rule,
	std::chrono::local_seconds                             start,
	std::chrono::local_days                                from,
	std::chrono::local_days                                to,
	Budget&                                                budget,
	const std::function<bool(std::chrono::local_seconds)>& visit);

}
