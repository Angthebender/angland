#pragma once

#include <span>

#include "config/config.hpp"

// Key binds the island makes in the running Hyprland. It never reads or writes a file of the compositor: the binds
// live in Hyprland's memory, so a config reload drops them and refresh() makes them again.
namespace Shortcuts {

/// @brief Makes the binds and cleans up what a crashed island left. Does nothing outside Hyprland.
void start(std::span<const Config::Shortcut> shortcuts);

/// @brief Changes only the binds that differ.
void apply(std::span<const Config::Shortcut> shortcuts);

/// @brief Makes the binds again after the compositor dropped them.
void refresh();

/// @brief Removes every bind the island made.
void stop();

}
