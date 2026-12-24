#pragma once

#include <cstdint>
#include <filesystem>
#include <source_location>
#include <vector>

#include "utils/color.hpp"

namespace Config {

/// @brief A reading the custom page can show; stored in the config by its number.
enum class CustomItem : uint8_t {
	Cpu,
	Ram,
	Battery,
	Workspaces,
	Window, // the focused window's app
};

/// @brief Number of CustomItem values; anything at or above it is invalid.
inline constexpr uint8_t k_custom_item_count{5};

/// @brief Allowed range of the custom page refresh interval, in seconds.
inline constexpr uint16_t k_custom_interval_min{1};
inline constexpr uint16_t k_custom_interval_max{3600};

/// @brief Allowed range of how many workspaces the custom page shows at once.
inline constexpr uint8_t k_custom_workspaces_min{1};
inline constexpr uint8_t k_custom_workspaces_max{10};

/// @brief Allowed range of the gap between custom page items, in logical pixels.
inline constexpr uint8_t k_custom_gap_min{0};
inline constexpr uint8_t k_custom_gap_max{40};

/// @brief Value of `zone` that sizes the reserved space from the pill and the window gaps.
inline constexpr int16_t k_zone_auto{-1};

/// @brief Allowed range of the gap above the pill, in logical pixels.
inline constexpr int16_t k_anchor_top_min{0};
inline constexpr int16_t k_anchor_top_max{40};

/// @brief Highest `liquid` and `frost`.
inline constexpr uint8_t k_glass_max{100};

/// @brief Configuration persisted as JSON; member names are the serialized keys, initializers the defaults.
struct AnglandConfig {
	// Space reserved for the island, from the screen edge. k_zone_auto leaves the same gap below the pill as above it.
	int16_t  zone{k_zone_auto};
	// Gap between the screen edge and the pill.
	int16_t  anchor_top{10};
	// 55 % black: the least tint that keeps white text readable over a white window.
	Color    color{"#0000008c"};
	// Show the island on every monitor, or only on the one that was focused when it started.
	bool     all_monitors{true};
	uint16_t fps{0};
	bool     blur{true};
	// Liquid Glass, where Hyprland runs hyprglass: how much the rim bends and how soft the middle is, 0 to 100.
	uint8_t  liquid{50};
	uint8_t  frost{50};
	bool     twenty_four_h{false};
	// Custom page items, left to right.
	std::vector<CustomItem> custom_items{CustomItem::Cpu, CustomItem::Ram, CustomItem::Battery};
	// Seconds between custom page refreshes; every item refreshes on the same tick.
	uint16_t custom_interval{1};
	// Most workspaces the custom page shows; past it, a window centered on the active one.
	uint8_t custom_workspaces{5};
	// Logical pixels between custom page items.
	uint8_t custom_gap{14};

	bool operator==(const AnglandConfig&) const = default;
};

/// @brief Loads the config file, writing the default config first if it is missing.
void init();

/// @brief Watches the config file; returns an fd that becomes readable when it changes, or -1.
[[nodiscard]] int watch();

/// @brief Handles a readable watch() fd; returns true if the settings changed. A broken file keeps the last good ones.
bool reload();

/// @brief Returns the config loaded by init().
[[nodiscard]] const AnglandConfig& get_config();

/// @brief Returns the path to the user's config file.
[[nodiscard]] std::filesystem::path get_path();

/// @brief Returns true if the config file exists.
[[nodiscard]] bool has_config();

/// @brief Reads JSON from the config file into t; returns true on success.
template<typename T>
bool read(T& t, std::source_location location = std::source_location::current());

/// @brief Merges t into the config file as JSON; returns true on success.
template<typename T>
bool write(const T& t, std::source_location location = std::source_location::current());

extern template bool read<AnglandConfig>(AnglandConfig&, std::source_location);

extern template bool write<AnglandConfig>(const AnglandConfig&, std::source_location);

}
