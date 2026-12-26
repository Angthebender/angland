#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <source_location>
#include <string>
#include <string_view>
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
	Weather,
	Clock, // date and time
	Volume,
	Music, // cover and visualizer, while there is a player
	Brightness,
};

/// @brief Number of CustomItem values; anything at or above it is invalid.
inline constexpr uint8_t k_custom_item_count{10};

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

/// @brief One entry of `shortcuts` as it stands in the file; Shortcuts::read_entries() checks it.
struct Shortcut {
	std::string keys{};   // "SUPER + SHIFT + T"
	std::string action{}; // a command of `angland`, e.g. "timer"
	bool        replace{}; // take the keys even if the Hyprland config uses them

	bool operator==(const Shortcut&) const = default;
};

/// @brief One entry of `device_icons`: a device that shows another icon than the one it would get.
struct DeviceIcon {
	std::string device{}; // "usb:054c:09cc", as the settings write it
	std::string icon{};   // a name from devices.txt, e.g. "headset"

	bool operator==(const DeviceIcon&) const = default;
};

/// @brief One entry of `plugins`: where a plugin shows. Without a place it does not run.
struct PluginPlace {
	std::string id{}; // the name of its folder
	bool        glance{};
	bool        pill{};
	bool        tools{};

	bool operator==(const PluginPlace&) const = default;
};

/// @brief Values of `resting_page`. An unknown value means the time.
inline constexpr std::string_view k_resting_time{"time"};
inline constexpr std::string_view k_resting_glance{"glance"};

/// @brief Values of `settings_appearance`. An unknown value means automatic.
inline constexpr std::string_view k_appearance_automatic{"automatic"};
inline constexpr std::string_view k_appearance_light{"light"};
inline constexpr std::string_view k_appearance_dark{"dark"};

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
	// Every monitor shows and does the same. Otherwise the island is on the one in use and the others rest.
	bool     mirror_monitors{false};
	uint16_t fps{0};
	bool     blur{true};
	// Liquid Glass, where Hyprland runs hyprglass: how much the rim bends and how soft the middle is, 0 to 100.
	uint8_t  liquid{50};
	uint8_t  frost{50};
	bool     twenty_four_h{false};
	// Show memory as "14.5 GB" rather than as a share of all there is.
	bool     memory_in_bytes{false};
	// What the pill shows at rest: "time", or "glance" for the page with the custom items.
	std::string resting_page{k_resting_time};
	// Where the wallpaper page looks for pictures. Empty means ~/Wallpaper, or a folder of a similar name.
	std::string wallpaper_folder{};
	// Offer to connect a calendar on the calendar page. Goes off for good once the line was closed.
	bool calendar_hint{true};
	// City of the weather, as shown, and where it is. Without a name there is no weather and nothing is loaded.
	std::string weather_city{};
	double      weather_latitude{};
	double      weather_longitude{};
	bool        weather_fahrenheit{false};
	// Open the pill for a moment when a device connects or disconnects.
	bool device_alerts{true};
	// Show the notifications of apps, unless another service does already.
	bool notifications{true};
	// Icons the user chose for single devices; everything else follows devices.txt.
	std::vector<DeviceIcon> device_icons{};
	// Look of the settings window: "automatic" follows the desktop, "light" or "dark". The island ignores it.
	std::string settings_appearance{k_appearance_automatic};
	// Keys that work everywhere under Hyprland; the island binds them while it runs. None until the user picks some:
	// binding keys changes the user's session.
	std::vector<Shortcut> shortcuts{};
	// Custom page items, left to right.
	std::vector<CustomItem> custom_items{CustomItem::Cpu, CustomItem::Ram, CustomItem::Battery, CustomItem::Brightness};
	// Seconds between custom page refreshes; every item refreshes on the same tick.
	uint16_t custom_interval{1};
	// Most workspaces the custom page shows; past it, a window centered on the active one.
	uint8_t custom_workspaces{5};
	// Logical pixels between custom page items.
	uint8_t custom_gap{14};

	// Plugins that are switched on, in the order they show. None runs before the user put it somewhere.
	std::vector<PluginPlace> plugins{};

	bool operator==(const AnglandConfig&) const = default;
};

/// @brief Returns the shortcuts the settings suggest.
[[nodiscard]] inline std::vector<Shortcut> get_suggested_shortcuts() {
	return {
		{.keys = "SUPER + SHIFT + T", .action = "timer"},
		{.keys = "SUPER + SHIFT + M", .action = "music"},
		{.keys = "SUPER + SHIFT + C", .action = "controls"},
		{.keys = "SUPER + SHIFT + G", .action = "glance"},
		{.keys = "SUPER + SHIFT + F", .action = "toggle"},
	};
}

/// @brief Loads the config file, writing the default config first if it is missing.
void init();

/// @brief Watches the config file; returns an fd that becomes readable when it changes, or -1.
[[nodiscard]] int watch();

/// @brief Handles a readable watch() fd; returns true if the settings changed. A broken file keeps the last good ones.
bool reload();

/// @brief Returns true once if a file of this name next to the config file changed; reload() is what notices it.
[[nodiscard]] bool take_change(std::string_view name);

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

/// @brief Reads the file, lets `edit` change it and writes it back, so that nothing else in it is touched. Returns false, and
/// leaves the file as it is, if it cannot be read. Safe away from the main thread; the watch then loads the new values.
bool change(const std::function<void(AnglandConfig& config)>& edit);

extern template bool read<AnglandConfig>(AnglandConfig&, std::source_location);

extern template bool write<AnglandConfig>(const AnglandConfig&, std::source_location);

}
