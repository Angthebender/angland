#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The connected calendars, in calendars.json. Their links open them to whoever has them, so they have a file of their
// own that only the user can read, and they never appear in a log line, an error text or on the control socket.
namespace Accounts {

inline constexpr size_t           k_max{10};
inline constexpr std::string_view k_file_name{"calendars.json"};

/// @brief One connected calendar.
struct Account {
	std::string                                      id_{}; // made up when it is added; safe to show and to write down
	std::string                                      name_{};
	std::string                                      link_{};
	std::string                                      color_{}; // #RRGGBB
	bool                                             is_enabled_{true};
	std::vector<std::pair<std::string, std::string>> other_{}; // keys we do not know, with their JSON

	bool operator==(const Account&) const = default;
};

/// @brief Why the file could not be used.
enum class FileError : uint8_t {
	Link,       // a symbolic link: the links would land wherever it points
	Unreadable, // no access, not a file, or far too large
	Broken,     // not the JSON we expect
	Unwritable,
};

/// @brief Why an address cannot be a calendar.
enum class LinkError : uint8_t {
	Empty,
	NotSecure, // http
	NotLink,
};

/// @brief Returns the path of calendars.json.
[[nodiscard]] std::filesystem::path get_path();

/// @brief Reads the file; an absent one is an empty list. Takes away other people's access if they have any.
[[nodiscard]] std::expected<std::vector<Account>, FileError> load();

/// @brief Replaces the file in one step, readable for the user only. Keys we do not know are kept.
[[nodiscard]] std::expected<void, FileError> save(std::span<const Account> accounts);

/// @brief Turns what someone pasted into an https address: webcal links become https, everything else is refused.
[[nodiscard]] std::expected<std::string, LinkError> normalize_link(std::string_view text);

/// @brief Returns a new random id.
[[nodiscard]] std::string make_id();

}
