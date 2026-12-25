#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// Files that only the user may read.
namespace PrivateFile {

/// @brief Why the file could not be used.
enum class Error : uint8_t {
	Link,       // a symbolic link: the content would land wherever it points
	Unreadable, // no access, not a file, or far too large
	Broken,     // not the JSON we expect
	Unwritable,
};

/// @brief Reads the whole file; nullopt if there is none. Takes away other people's access if they have any.
[[nodiscard]] std::expected<std::optional<std::string>, Error> read(const std::filesystem::path& path);

/// @brief Replaces the file in one step, so that a crash leaves the old one or the new one. Makes its folder.
[[nodiscard]] bool replace(const std::filesystem::path& path, std::string_view text);

}
