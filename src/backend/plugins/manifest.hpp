#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What a plugin says about itself, and what it says while it runs. docs/PLUGINS.md is the description for its author.
namespace Plugin {

inline constexpr size_t k_max_text{40};    // characters of a reading
inline constexpr size_t k_max_line{1024};  // bytes of a line it prints
inline constexpr int    k_max_every{86400};

/// @brief A plugin's folder and its plugin.json.
struct Manifest {
	std::string              id_{}; // the name of its folder
	std::string              name_{};
	std::string              description_{};
	std::string              icon_{};  // the path of a PNG, or the name of one of our glyphs, or nothing
	std::vector<std::string> run_{};   // the program and its arguments
	std::vector<std::string> click_{}; // the same for a click
	int                      every_{}; // seconds from run to run; 0 if it keeps running
	std::filesystem::path    folder_{};

	bool operator==(const Manifest&) const = default;
};

enum class Level : uint8_t {
	Normal,
	Warning,
	Error,
};

/// @brief What it shows now; without text only its icon.
struct Reading {
	std::string text_{};
	Level       level_{};
	bool        is_shown_{};

	bool operator==(const Reading&) const = default;
};

/// @brief Returns true for a name of lower case letters, digits, '-' and '_'.
[[nodiscard]] bool is_valid_id(std::string_view id);

/// @brief Reads the plugin.json of a folder, or returns nullopt if there is none or it is no use.
[[nodiscard]] std::optional<Manifest> read_manifest(const std::filesystem::path& folder);

/// @brief Reads a line of its output: plain text, or an object with "text", "level" and "hide".
[[nodiscard]] Reading parse_line(std::string_view line);

/// @brief Returns where the user puts plugins.
[[nodiscard]] std::filesystem::path get_user_folder();

/// @brief Returns every plugin there is, the user's before those in `shipped`; the first of a name wins.
[[nodiscard]] std::vector<Manifest> find_all(const std::filesystem::path& shipped);

}
