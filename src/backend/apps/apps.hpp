#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

// The programs that are installed, how to find one of them by a few letters, and how to start it. Everything here that reads or
// writes files belongs on a worker.
namespace Apps {

struct App {
	std::string              id_{};       // "org.gnome.Nautilus"
	std::string              name_{};     // in the user's language
	std::string              icon_{};     // a name or a path
	std::string              folder_{};   // where it wants to be started, or empty
	std::vector<std::string> command_{};  // ready to run
	bool                     needs_terminal_{};
	// What is searched, folded.
	std::string              folded_name_{};
	std::string              folded_program_{};
	std::string              folded_words_{}; // generic name and keywords
};

/// @brief Reads the desktop entries of all programs that want to be shown here, sorted by name.
[[nodiscard]] std::vector<App> read_all(const std::stop_token& token);

/// @brief Splits an Exec line into words, without what stands for files. `name` and `icon` fill in for %c and %i.
[[nodiscard]] std::vector<std::string> split_exec(std::string_view exec, const std::string& name, const std::string& icon);

/// @brief Returns the words that open a terminal which runs what follows them; empty if there is none.
[[nodiscard]] std::vector<std::string> find_terminal();

/// @brief Returns the path of a program, or an empty string.
[[nodiscard]] std::string find_program(std::string_view name);

/// @brief How often a program was started, with the past counting less and less.
struct Use {
	double  score{};
	int64_t last{}; // seconds since 1970

	/// @brief Returns what the score is worth at `now`: half of it is gone after two weeks.
	[[nodiscard]] double get_weight(int64_t now) const;
};
using Uses = std::map<std::string, Use>;

[[nodiscard]] Uses read_uses();

/// @brief Counts one more start.
void add_use(Uses& uses, const std::string& id, int64_t now);

/// @brief Saves them, for this user only.
bool write_uses(const Uses& uses);

/// @brief Lower case, and without the accents of western Europe.
[[nodiscard]] std::string fold(std::string_view text);

/// @brief Returns the places in `apps` that fit `query`, best first; without one all of them, the most used first.
[[nodiscard]] std::vector<std::size_t> find(std::span<const App> apps, const Uses& uses, int64_t now, std::string_view query);

/// @brief Returns a PNG or SVG file for an icon, `side` pixels large or more where there is one; empty if there is none.
[[nodiscard]] std::string find_icon(const std::string& icon, int side);

/// @brief Returns the PNG that an SVG file was drawn to, drawing it if needed; empty if that does not work.
[[nodiscard]] std::string draw_svg(const std::string& path, int side, const std::stop_token& token);

/// @brief Folders with shared files, the user's own first.
[[nodiscard]] std::vector<std::string> get_data_folders();

}
