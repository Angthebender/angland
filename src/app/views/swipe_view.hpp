#pragma once

#include <cstdint>

#include "scene/context.hpp"
#include "utils/struct.hpp"

// Collapsed island: the clock, with the music page (drag right) and the custom page, called Glance (drag left).
namespace SwipeView {

/// @brief Font handles used by the collapsed pages.
struct Fonts {
	FontHandle clock_{};
};

/// @brief Registers the context, fonts and page callback.
/// `on_page` runs when a swipe settles or the shown page changes width.
/// `on_lift` runs while the pill is dragged up, with the distance (negative), and once more on release.
void init(Object::Context& ctx,
	const Fonts&           fonts,
	void (*on_page)(StateType),
	void (*on_lift)(float dy, bool is_released));

/// @brief Builds the pages on the background, showing `page` (Clock, Music or Custom).
void start(Object::Handle bg, StateType page);

/// @brief Destroys the pages and unbinds the drag handlers.
void stop();

/// @brief Notes that the user went to `page`: Glance then stays there although music plays.
void choose(StateType page);

/// @brief Returns true if Glance is there and shows the weather at this x of the surface.
[[nodiscard]] bool is_weather_at(float x);

/// @brief Returns true if the page would take the cover over from the player.
[[nodiscard]] bool takes_parts(StateType page);

/// @brief Returns the island width in pixels for a collapsed page.
[[nodiscard]] uint32_t get_width(StateType state);

}
