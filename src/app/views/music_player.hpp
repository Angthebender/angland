#pragma once

#include "scene/context.hpp"
#include "scene/struct.hpp"
#include "utils/struct.hpp"

namespace MusicPlayerView {

/// @brief Size and corner radius of the expanded player. The height is the content plus equal padding.
inline constexpr float k_width{372.f};
inline constexpr float k_height{148.f};
inline constexpr float k_radius{36.f};

/// @brief Font handles used by the music player view.
struct Fonts {
	FontHandle title_{};
	FontHandle artist_{};
	FontHandle time_{};
};

/// @brief Builds and starts the music player view on the given background.
void start(Object::Context& ctx, Object::Handle bg, const Fonts& fonts);

/// @brief Returns the part of the content that is not shared with the pill, or an empty handle.
[[nodiscard]] Object::Handle get_rest();

/// @brief Creates the note that stands in for artwork, 28 px a side.
Object::Handle make_note(Object::Context& ctx, Object::Handle parent);

/// @brief Stops the music player. Destroys its content only while that still belongs to the background,
/// so a caller may take the content away first, e.g. to fade it out.
void stop();

}
