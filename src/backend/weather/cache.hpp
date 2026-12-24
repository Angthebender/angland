#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

#include "backend/weather/open_meteo.hpp"

// The last forecast on disk, so that a start without a network has something to show. Only the user can read the file:
// it says where they are.
namespace WeatherCache {

struct Entry {
	OpenMeteo::Place         place_{};
	std::chrono::sys_seconds updated_{};
	OpenMeteo::Forecast      forecast_{};
};

/// @brief Returns the path of the file; empty without a home folder.
[[nodiscard]] std::string get_path();

/// @brief Replaces the file with an answer of the service, as it came. Not for the frame loop.
bool save(const OpenMeteo::Place& place, std::chrono::sys_seconds updated, std::string_view answer);

/// @brief Reads the file; nullopt if there is none or it is broken. Not for the frame loop.
[[nodiscard]] std::optional<Entry> load();

}
