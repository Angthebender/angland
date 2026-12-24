#pragma once

#include <chrono>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "backend/calendar/feed.hpp"

// What the island tells the settings app about its calendars: a small file in XDG_RUNTIME_DIR, so in memory, that has
// neither links nor names nor anything about events.
namespace Status {

/// @brief How one calendar is doing.
struct Entry {
	std::string                                          id_{};
	Feed::Result                                         result_{};
	std::optional<std::chrono::system_clock::time_point> updated_{}; // when its events were last known to be right
	bool                                                 is_loading_{};
};

/// @brief Returns the path of the file, one per Wayland display; empty without a usable XDG_RUNTIME_DIR.
[[nodiscard]] std::string get_path();

/// @brief Replaces the file.
void save(std::span<const Entry> entries);

/// @brief Reads the file; empty if there is none.
[[nodiscard]] std::vector<Entry> load();

/// @brief Removes the file.
void remove();

/// @brief Says how long ago something was: "just now", "5 min ago", "2 hours ago", "3 days ago".
[[nodiscard]] std::string format_age(std::chrono::system_clock::duration age);

}
