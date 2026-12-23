#pragma once

#include <chrono>
#include <string_view>
#include <vector>

// Time zones as calendars name them.
namespace Zones {

/// @brief A zone described in the file itself: from each moment on, clocks are `offset_` ahead of UTC.
struct Custom {
	struct Change {
		std::chrono::local_seconds at_{}; // on the clock that is being changed
		std::chrono::seconds       offset_{};
	};

	std::chrono::seconds before_{};  // offset before the first change
	std::vector<Change>  changes_{}; // in order
};

/// @brief Where a wall-clock time belongs. The pointers live as long as the time zone database, or the calendar.
struct Zone {
	const std::chrono::time_zone* known_{};
	const Custom*                 custom_{};

	/// @brief Turns wall-clock time into an instant. A time that a clock change skips moves by the length of the gap;
	/// of a time that happens twice, the first is meant.
	[[nodiscard]] std::chrono::sys_seconds to_sys(std::chrono::local_seconds time) const;
};

/// @brief Finds a zone by its IANA name, by an IANA name at the end of a path, or by its Windows name; nullptr if
/// there is none.
[[nodiscard]] const std::chrono::time_zone* find(std::string_view name);

/// @brief Returns UTC.
[[nodiscard]] const std::chrono::time_zone* get_utc();

}
