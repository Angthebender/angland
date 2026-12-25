#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <poll.h>

#include "backend/calendar/ics.hpp"
#include "backend/calendar/own.hpp"
#include "utils/color.hpp"

// The events of the connected calendars, in memory only. Loads them when they are needed and otherwise sleeps:
// a while after the start, when the calendar opens, when calendars.json changes, and every half hour.
namespace Calendars {

/// @brief Most calendars at a time; `Entry::calendar_` is smaller.
inline constexpr size_t k_max{10};

/// @brief `Entry::calendar_` of the events that the user made in the island.
inline constexpr uint8_t k_own{k_max};

/// @brief One event as a month shows it. The texts belong to the Month.
struct Entry {
	std::string_view           title_{};
	std::string_view           location_{};
	std::string_view           link_{};
	Color                      color_{};
	uint8_t                    calendar_{};
	uint64_t                   own_id_{}; // of an event that can be changed here; else 0
	bool                       is_all_day_{};
	std::chrono::local_seconds start_{};
	std::chrono::local_seconds end_{};
	std::chrono::local_days    first_day_{};
	std::chrono::local_days    last_day_{};
};

/// @brief Everything in one month: all-day events first, then by time.
struct Month {
	std::vector<std::shared_ptr<const Ics::Calendar>> owners_{};
	std::vector<Entry>                                entries_{};
};

/// @brief Reads which calendars there are; `listener` runs whenever something to show has changed.
void init(void (*listener)());

/// @brief Ends all loading and forgets the events.
void shutdown();

/// @brief Reads calendars.json again.
void reload();

/// @brief Loads again what is older than ten minutes; call it when the calendar opens.
void refresh();

/// @brief Returns true if a calendar is connected and turned on.
[[nodiscard]] bool has_calendars();

/// @brief Returns true while no calendar has given an answer yet, so an empty day means nothing.
[[nodiscard]] bool is_waiting();

/// @brief Returns a month, or nullptr until it has been worked out; the listener runs when it is there.
[[nodiscard]] std::shared_ptr<const Month> get_month(std::chrono::year_month month);

/// @brief Forgets the worked out months, not the events; call it when the calendar closes.
void release_months();

/// @brief Returns an event the user made, as it was entered; nullopt if there is none with this number.
[[nodiscard]] std::optional<Own::Event> get_own(uint64_t id);

/// @brief Adds an event, or replaces the one with its number. It is on the disk a moment later.
void save_own(Own::Event event);

void remove_own(uint64_t id);

/// @brief A quiet line about calendars that did not load; empty if all is well.
struct Note {
	std::string text_{};
	bool        is_link_problem_{}; // the settings can help, waiting cannot
};

[[nodiscard]] Note get_note();

/// @brief Returns true if the calendar may offer to connect one.
[[nodiscard]] bool is_hint_wanted();

/// @brief Never offers it again.
void dismiss_hint();

/// @brief Adds the fds the main loop has to watch.
void append_poll_fds(std::vector<pollfd>& out);

/// @brief Returns when process() has to run even if no fd is ready.
[[nodiscard]] std::optional<std::chrono::steady_clock::time_point> get_next_deadline();

/// @brief Drives downloads and takes over finished work.
void process(std::span<const pollfd> ready);

}
