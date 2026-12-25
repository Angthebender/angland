#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include "backend/calendar/feed.hpp"

// Weather and city search from open-meteo.com, which asks for no key. Temperatures are in °C throughout; only the text
// of one is converted, so changing the unit loads nothing.
namespace OpenMeteo {

/// @brief A place to ask the weather for.
struct Place {
	double latitude_{};
	double longitude_{};

	bool operator==(const Place&) const = default;
};

struct Hour {
	std::chrono::sys_seconds time_{};
	float                    temperature_{};
	std::optional<uint8_t>   rain_{}; // chance in percent
	uint8_t                  code_{}; // WMO weather code
	bool                     is_day_{};
};

struct Day {
	std::chrono::sys_seconds start_{};
	float                    high_{};
	float                    low_{};
	std::optional<uint8_t>   code_{}; // the worst of the day
	std::optional<uint8_t>   rain_{}; // highest chance of the day in percent
};

struct Forecast {
	std::chrono::seconds offset_{}; // of the place's clock to UTC
	float                temperature_{};
	float                feels_like_{};
	uint8_t              code_{};
	bool                 is_day_{};
	std::vector<Hour>    hours_{};
	std::vector<Day>     days_{};
};

/// @brief What to show at a moment.
struct Outlook {
	std::optional<Day>     day_{};
	std::optional<uint8_t> rain_{};  // highest chance in what is left of the day
	std::vector<Hour>      hours_{}; // the next ones; empty once the forecast has run out
};

/// @brief A city that a search found.
struct City {
	std::string name_{};
	std::string region_{}; // "Texas, United States"
	Place       place_{};
};

/// @brief Returns the address of a forecast. The place is rounded to about a kilometer: weather needs no more.
[[nodiscard]] std::string make_forecast_link(const Place& place);

/// @brief Reads a forecast; nullopt if it is not one or lacks what is shown.
[[nodiscard]] std::optional<Forecast> parse_forecast(std::string_view json);

/// @brief Picks the day and the next `count` hours out of a forecast.
[[nodiscard]] Outlook get_outlook(const Forecast& forecast, std::chrono::sys_seconds now, size_t count);

/// @brief Returns today and the days after it.
[[nodiscard]] std::span<const Day> get_week(const Forecast& forecast, std::chrono::sys_seconds now);

/// @brief Finds cities by name and returns when that is done; none found is an empty list. Not for the frame loop.
[[nodiscard]] std::expected<std::vector<City>, Feed::Result> search(std::string_view name, std::stop_token stop);

/// @brief Reads the answer of a city search; nullopt if it is not one.
[[nodiscard]] std::optional<std::vector<City>> parse_cities(std::string_view json);

/// @brief Names the weather behind a WMO code: "Light Rain".
[[nodiscard]] std::string_view describe(uint8_t code, bool is_day);

/// @brief Returns the picture for a WMO code, a file in weather-icons without extension.
[[nodiscard]] std::string_view get_icon(uint8_t code, bool is_day);

/// @brief Writes a temperature: "7°".
[[nodiscard]] std::string format_temperature(float celsius, bool is_fahrenheit);

}
