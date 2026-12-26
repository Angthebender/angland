#pragma once

#include <cstdint>

#include "scene/context.hpp"
#include "scene/struct.hpp"
#include "utils/struct.hpp"

// Transient OSD for volume / brightness / power changes. It owns the SysInfo listener for
// the whole session and switches the island into StateType::Osd on its own.
namespace SysInfoView {

/// @brief Registers the OSD context and state-switch callback.
/// `switch_state` is how the OSD opens itself and later returns to the previous state.
void init(Object::Context& ctx, void (*switch_state)(StateType));

/// @brief Removes the SysInfo listener and stops the OSD.
void shutdown();

/// @brief Builds and shows the OSD on the given background.
void start(Object::Handle bg);

/// @brief Hides the OSD and destroys its nodes.
void stop();

/// @brief What scrolling on the pill changes.
enum class Dial : uint8_t {
	Volume,
	Brightness,
};

/// @brief Turns the volume or the brightness by a distance scrolled on the pill, and shows it. While the popup of one of
/// them is open, that one goes on, whatever is asked for: what the pointer was on is gone.
/// Returns how far that went past the lowest (negative) or highest (positive) level, in the same pixels.
[[nodiscard]] float turn(Dial dial, float dy);

/// @brief Mutes or unmutes the sound; the change opens the OSD.
void toggle_mute();

/// @brief Returns the OSD width in pixels for the current kind.
[[nodiscard]] uint32_t get_width();

}
