#pragma once

#include <cstdint>
#include <vector>

#include "backend/effects/glass.hpp"
#include "config/config.hpp"
#include "utils/color.hpp"
#include "utils/struct.hpp"

namespace Settings {

/// @brief A reading the custom page can show.
using CustomItem = Config::CustomItem;

/// @brief Application-wide settings loaded from the config file.
struct AppSettings {
	uint16_t                fps_{}; // frame cap; 0 = uncapped
	float                   anchor_top_{}; // gap above the pill, logical pixels
	bool                    is_blur_{false};
	bool                    is_24h_{true};
	bool                    is_memory_in_bytes_{false};
	StateType               resting_page_{StateType::Clock}; // Clock or Custom
	std::vector<CustomItem> custom_items_{};    // left to right, no duplicates
	uint16_t                custom_interval_{1}; // seconds between custom page refreshes
	uint8_t                 custom_workspaces_{5}; // most workspaces the custom page shows
	uint8_t                 custom_gap_{14};       // logical pixels between custom page items
};

/// @brief Returns the loaded application settings.
[[nodiscard]] const AppSettings& get_settings();

/// @brief Returns the island's color, never so clear that glass would find no shape to fill.
[[nodiscard]] Color get_tint();

/// @brief Returns the look of the glass behind the island.
[[nodiscard]] Glass::Look get_glass();

/// @brief Changes the unit of memory at once; saving it is up to the caller.
void set_memory_in_bytes(bool is_in_bytes);

/// @brief Applies the loaded config to the settings.
void init();

}
