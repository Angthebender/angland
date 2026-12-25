#pragma once

#include <string>
#include <vector>

#include "backend/devices/identify.hpp"

// The devices the settings can give another icon: a small file in XDG_RUNTIME_DIR, so in memory. No addresses.
namespace Recent {

struct Entry {
	std::string   key_{};
	std::string   name_{};
	Devices::Kind kind_{}; // without the user's choice
};

/// @brief Returns the path of the file, one per Wayland display; empty without a usable XDG_RUNTIME_DIR.
[[nodiscard]] std::string get_path();

/// @brief Replaces the file.
void save(const std::vector<Entry>& entries);

/// @brief Reads the file; empty if there is none.
[[nodiscard]] std::vector<Entry> load();

void remove();

}
