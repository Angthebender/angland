#pragma once

#include <cstdint>
#include <optional>

#include "app/views/status_items.hpp"
#include "scene/context.hpp"
#include "utils/liquid.hpp"
#include "utils/struct.hpp"

// The pills of the monitors the island is not on: the time, and the dots for camera and microphone. Each has a small
// scene of its own. The island takes over from such a pill when it comes, and leaves one behind when it goes.
namespace IdlePills {

/// @brief Sets the font of the time.
void init(FontHandle font);

/// @brief Frees the scenes; call before the renderer goes.
void shutdown();

/// @brief Lets the pill of `output` start in the shape the island had there and shrink to its own.
void leave_behind(uint32_t output, const Liquid::Shape& from);

/// @brief Returns the shape of a monitor's pill, for the island that is about to take its place.
[[nodiscard]] std::optional<Liquid::Shape> get_shape(uint32_t output);

/// @brief Slides them out of the screen or back.
void set_hidden(bool is_hidden);

void set_privacy(const StatusItems::Privacy& privacy);

/// @brief Applies changed settings.
void refresh();

/// @brief Follows the monitors, advances the animations and tells Wayland where the pills are.
void update(float dt_ms);

/// @brief Returns true while one of them moves.
[[nodiscard]] bool is_animating();

/// @brief Returns the scene of a monitor's pill; nullptr if it has none.
[[nodiscard]] Object::Context* get_scene(uint32_t output);

}
