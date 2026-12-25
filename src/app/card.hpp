#pragma once

#include <cstdint>

#include "scene/context.hpp"

// A card at the top right of the monitor in use. It has a scene and a surface of its own, and both the surface
// and its memory are gone while nothing is shown.
namespace Card {

/// @brief Starts taking input for the card.
void init();

/// @brief Frees the scene; call before the renderer goes.
void shutdown();

/// @brief Returns the scene the content is built in.
[[nodiscard]] Object::Context& get_scene();

/// @brief Slides the card in, or changes the size of the open one; `is_above` puts it over fullscreen
/// windows; otherwise it goes to a monitor without one, if there is any.
/// Returns the parent for the content.
Object::Handle open(float width, float height, float radius, bool is_above);

/// @brief Slides it out to the side.
void close();

/// @brief Returns true from open() until close().
[[nodiscard]] bool is_open();

/// @brief Puts the card `dx` pixels to the right of its place, while a finger pulls it.
void pull(float dx);

/// @brief Lets go of it, so that it springs back.
void release();

/// @brief Runs the callbacks of the card's input; returns true if there were any.
bool dispatch_events();

/// @brief Advances the animations and tells Wayland where the card is.
void update(float dt_ms);

[[nodiscard]] bool is_animating();

/// @brief Returns true if `output` stands for the card's surface.
[[nodiscard]] bool is_card(uint32_t output);

}
