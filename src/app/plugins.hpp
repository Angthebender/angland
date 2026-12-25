#pragma once

#include <chrono>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <poll.h>

#include "backend/plugins/manifest.hpp"

// Runs the plugins that are switched on and tells the pill what they say. One without a place does not run at all.
namespace Plugins {

enum class Place : uint8_t {
	Glance,
	Pill,  // beside the time
	Tools, // a button
};

/// @brief A plugin in one place.
struct Entry {
	std::string     id_{};
	std::string     icon_{}; // a path, or nothing
	Plugin::Reading reading_{};
};

/// @brief `on_change` runs when a reading changed, `on_layout` when plugins came or went.
void init(void (*on_change)(), void (*on_layout)());

/// @brief Ends all of them.
void shutdown();

/// @brief Starts and ends plugins as the config says now.
void apply_config();

/// @brief Returns the plugins in a place, in the order of the config.
[[nodiscard]] std::vector<Entry> get_entries(Place place);

/// @brief Runs what a plugin wants for a click; does nothing if it wants none.
void click(std::string_view id);

void append_poll_fds(std::vector<pollfd>& out);

[[nodiscard]] std::optional<std::chrono::steady_clock::time_point> get_next_deadline();

void process();

}
