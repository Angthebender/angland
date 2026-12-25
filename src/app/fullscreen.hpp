#pragma once

#include <cstdint>

// Knows which monitors a fullscreen window covers. A maximized window does not count: it leaves the island its space.
// Hyprland only; elsewhere nothing is ever covered.
namespace Fullscreen {

/// @brief Starts following the compositor; `listener` hears of every change.
void init(void (*listener)());

/// @brief Stops following.
void shutdown();

/// @brief Returns true if a fullscreen window is what this monitor shows.
[[nodiscard]] bool covers(uint32_t output);

/// @brief Returns the fd that becomes readable when an answer of the compositor is there, or -1.
[[nodiscard]] int get_fd();

/// @brief Takes the answers.
void process();

}
