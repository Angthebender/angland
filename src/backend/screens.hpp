#pragma once

// Turns the monitors off and nothing else: programs, sound and the network go on. Any key or movement brings them back.
namespace Screens {

/// @brief Gets ready; `on_wake` runs when the monitors are back.
void open(void (*on_wake)());

/// @brief Returns whether the compositor can do it, both the dark and the way back.
[[nodiscard]] bool can_darken();

/// @brief Turns the monitors off as soon as mouse and keyboard have rested for a moment, or letting go of the button would wake
/// them again.
void darken();

/// @brief Takes back a darken() that has not happened yet. Monitors that are dark stay so until somebody wakes them.
void close();

/// @brief Turns them on again and lets go of everything; before the connection to the compositor ends.
void shutdown();

}
