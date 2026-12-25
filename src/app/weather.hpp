#pragma once

#include <chrono>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <poll.h>

#include "backend/weather/open_meteo.hpp"

// The weather of the city from the settings. Without a city nothing is loaded and nothing runs. With one it loads every
// half hour and after the computer woke up; in between a single timer sleeps.
namespace Weather {

/// @brief Reads the last forecast from disk; `listener` runs whenever something to show has changed.
void init(void (*listener)());

/// @brief Ends all loading.
void shutdown();

/// @brief Follows the city from the settings.
void apply_config();

/// @brief Loads again what is older than ten minutes; call it when the page opens.
void refresh();

/// @brief What a search for a city ended with; nullopt if the server could not be asked.
using Cities = std::optional<std::vector<OpenMeteo::City>>;

/// @brief Asks open-meteo.com for cities of this name; `on_done` runs once, unless another search came after it.
void find_cities(std::string name, void (*on_done)(Cities cities));

/// @brief Shows the weather of another city from now on, and saves that in the settings.
void use_city(const OpenMeteo::City& city);

/// @brief Switches between °C and °F, and saves that in the settings.
void toggle_unit();

/// @brief Returns true if a city is set.
[[nodiscard]] bool has_place();

/// @brief Returns the last forecast, however old; nullptr until there is one.
[[nodiscard]] const OpenMeteo::Forecast* get_forecast();

/// @brief Returns how old the last forecast is.
[[nodiscard]] std::chrono::seconds get_age();

/// @brief Returns true once the forecast is so old that it has to say so wherever it is shown.
[[nodiscard]] bool is_stale();

/// @brief A quiet line about the state: "Updated 5 min ago", "Offline · 2 hours ago".
[[nodiscard]] std::string get_note();

/// @brief Writes a temperature in the unit from the settings.
[[nodiscard]] std::string format_temperature(float celsius);

/// @brief Adds the fds the main loop has to watch.
void append_poll_fds(std::vector<pollfd>& out);

/// @brief Returns when process() has to run even if no fd is ready.
[[nodiscard]] std::optional<std::chrono::steady_clock::time_point> get_next_deadline();

/// @brief Drives the download and the timer, and takes over finished work.
void process(std::span<const pollfd> ready);

}
