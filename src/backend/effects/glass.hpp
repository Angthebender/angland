#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

// Real refraction needs the pixels behind the island, and only the compositor has those. The hyprglass plugin for
// Hyprland bends them; this writes the look of the island's glass as a file that the user's Hyprland config loads.

namespace Glass {

/// @brief How the island's glass looks.
struct Look {
	uint8_t liquid_{}; // how much the rim bends, 0 to 100
	uint8_t frost_{};  // how soft and dim the middle is, 0 to 100
	bool    is_on_{};  // off for a solid tint, which would hide the glass and still pay for it
	float   alpha_{1.f}; // of the island's tint; the edge of the glass fades in over it
	float   scale_{1.f}; // of the monitor; hyprglass counts bend and blur in its real pixels

	bool operator==(const Look&) const = default;
};

/// @brief Least alpha of the island where glass may be behind it: the glass covers what is drawn, so without any
/// tint there would be nothing to cover.
inline constexpr float k_min_alpha{.08f};

/// @brief Whether the running compositor can show the glass.
enum class State : uint8_t {
	NoPlugin, // not Hyprland with a Lua config and hyprglass
	NoLine,   // hyprglass runs, but the config does not load our file
	Ready,
};

/// @brief Returns the Lua code for a look.
[[nodiscard]] std::string build(const Look& look);

/// @brief Returns the path of the file with that code.
[[nodiscard]] std::filesystem::path get_path();

/// @brief Asks the compositor; takes a few milliseconds.
[[nodiscard]] State probe();

/// @brief Returns the smallest monitor scale in the reply to `j/monitors`, 1 if there is none. The smallest, because
/// too little bend looks calm on the other monitor and too much tears the picture.
[[nodiscard]] float parse_scale(std::string_view monitors);

/// @brief Writes the look for the present monitors if it changed, and lets Hyprland read its config again if it shows another one.
void apply(Look look);

}
