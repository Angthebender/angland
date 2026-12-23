#pragma once

// The switches of Control Center that belong to the island itself. They last until it quits.
namespace Modes {

/// @brief Returns true while the island must not make a sound.
[[nodiscard]] bool is_silent();

void set_silent(bool is_on);

/// @brief Returns true if this compositor lets the island warm the screens.
[[nodiscard]] bool has_night();

/// @brief Returns true while the screens are warm, or on their way there.
[[nodiscard]] bool is_night();

/// @brief Fades the screens to warmer colors or back.
void set_night(bool is_on);

}
