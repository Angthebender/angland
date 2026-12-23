#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "backend/calendar/recurrence.hpp"
#include "backend/calendar/zones.hpp"

// iCalendar files (RFC 5545), read only. Every byte comes from a stranger.
namespace Ics {

/// @brief How an event repeats, with the dates added to and taken from it.
struct Repeat {
	std::optional<Recurrence::Rule>       rule_{};
	std::vector<std::chrono::sys_seconds> added_{};
	std::vector<std::chrono::sys_seconds> removed_{};      // sorted
	std::vector<std::chrono::local_days>  removed_days_{}; // sorted
};

/// @brief One event, or one that repeats. All-day events begin at midnight and last whole days.
struct Event {
	std::string                title_{};
	std::string                location_{};
	std::string                link_{}; // https, checked, to open in a browser; may be empty
	std::chrono::local_seconds start_{};
	std::chrono::seconds       duration_{};
	Zones::Zone                zone_{};
	std::unique_ptr<Repeat>    repeat_{};
	bool                       is_all_day_{};
	bool                       is_floating_{}; // the same wall-clock time wherever the reader is
};

/// @brief A whole file.
struct Calendar {
	std::string                                 name_{}; // as the owner calls it; may be empty
	std::vector<Event>                          events_{};
	std::vector<std::unique_ptr<Zones::Custom>> zones_{};
	bool                                        is_cut_{}; // it held more events than are kept
};

/// @brief One time an event takes place, in the reader's time zone.
struct Occurrence {
	uint32_t                   event_{}; // index into Calendar::events_
	std::chrono::local_seconds start_{};
	std::chrono::local_seconds end_{};
	std::chrono::local_days    first_day_{};
	std::chrono::local_days    last_day_{};
};

/// @brief Why a text is no calendar.
enum class ParseError : uint8_t {
	NotCalendar,
	Cancelled,
};

/// @brief Reads a file. Broken parts are left out; only a text that is no calendar at all is an error.
[[nodiscard]] std::expected<Calendar, ParseError> parse(std::string_view text, std::stop_token stop = {});

/// @brief Lists what happens from the first to the last day, in no order. Both are days in `reader`.
[[nodiscard]] std::vector<Occurrence> expand(const Calendar& calendar,
	std::chrono::local_days                                  first,
	std::chrono::local_days                                  last,
	const std::chrono::time_zone&                            reader,
	std::stop_token                                          stop = {});

/// @brief Returns true for a web address that is safe to hand to a browser.
[[nodiscard]] bool is_safe_link(std::string_view link);

/// @brief Returns what people call the video meetings at an address, e.g. "Zoom"; empty for any other address.
[[nodiscard]] std::string_view get_service(std::string_view link);

/// @brief Finds the address of a video meeting in a text; empty if there is none.
[[nodiscard]] std::string find_meeting_link(std::string_view text);

/// @brief Makes one clean line of a stranger's text: valid UTF-8, no control or direction marks, at most `max_bytes`.
[[nodiscard]] std::string clean_line(std::string_view text, size_t max_bytes);

}
