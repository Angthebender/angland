#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "backend/calendar/ics.hpp"
#include "backend/calendar/private_file.hpp"

// The events that the user makes in the island, in events.json beside the config. Their times are wall-clock times:
// lunch is at one, wherever one is.
namespace Own {

inline constexpr size_t           k_max_events{2000};
inline constexpr size_t           k_max_title{200}; // bytes
inline constexpr std::string_view k_file_name{"events.json"};

enum class Repeats : uint8_t {
	Never,
	Daily,
	Weekly,
	Monthly,
	Yearly,
};

inline constexpr uint8_t k_repeats_count{5};

struct Event {
	uint64_t                   id_{}; // from 1
	std::string                title_{};
	std::chrono::local_seconds start_{}; // midnight for an all-day event
	std::chrono::minutes       duration_{};
	bool                       is_all_day_{};
	Repeats                    repeats_{};

	bool operator==(const Event&) const = default;
};

[[nodiscard]] std::filesystem::path get_path();

/// @brief Reads the file; an absent one is an empty list. One broken event makes it Broken: leaving it out would lose
/// it with the next save.
[[nodiscard]] std::expected<std::vector<Event>, PrivateFile::Error> load();

/// @brief Replaces the file in one step.
[[nodiscard]] bool save(std::span<const Event> events);

/// @brief Makes an event of a line like "Lunch 1pm-2pm": the last time in it is when, the rest is what. Without a time
/// it takes all day, and without an end one hour. Where clocks show 12 hours, "3:30" is in the afternoon.
[[nodiscard]] Event read_line(std::string_view line, std::chrono::local_days day, bool is_24h);

/// @brief Writes the line that read_line() makes the same event of.
[[nodiscard]] std::string write_line(const Event& event, bool is_24h);

/// @brief Makes a calendar with the events in the same order.
[[nodiscard]] Ics::Calendar to_calendar(std::span<const Event> events);

}
