#pragma once

#include "app/views/widgets.hpp"
#include "scene/context.hpp"
#include "utils/struct.hpp"

// The artwork and the visualizer. There is one of each: the pill's music page and the open player hand them to each
// other, so they travel between their two places instead of fading out here and in there.
namespace MusicParts {

/// @brief A cover, or a note on a tile where there is none.
struct Cover {
	Object::Handle group_{};
	Object::Handle tile_{}, note_{}, art_{};
};

/// @brief Creates a cover without a size.
[[nodiscard]] Cover make_cover(Object::Context& ctx, Object::Handle parent);

/// @brief Creates one as large as in the pill and shows the current cover on it.
[[nodiscard]] Cover make_pill_cover(Object::Context& ctx, Object::Handle parent);

/// @brief Shows the current cover, or the note without one.
void refresh_cover(Object::Context& ctx, const Cover& cover);

/// @brief Where the parts are. `x` counts from the island's middle, `y` from its top.
struct Layout {
	Frame             art_{};
	float             art_radius_{};
	float             note_{}; // side of the note that stands in for missing artwork
	Widgets::BarStyle bars_{};
	float             bars_x_{}; // middle of the visualizer
	float             bars_y_{};
	bool              has_bars_{true};
};

/// @brief The pill: as wide as the clock, so swiping between them moves only the content.
inline constexpr float k_pill_width{140.f};
inline constexpr float k_pill_art{26.f};
inline constexpr float k_pill_art_margin{7.f};
inline constexpr float k_pill_bars_margin{13.f};
inline constexpr Layout k_pill{
	.art_        = {k_pill_width * -.5f + k_pill_art_margin, (Widgets::k_page_height - k_pill_art) * .5f, k_pill_art, k_pill_art},
	.art_radius_ = 9.f, // leaves the same rim in the pill's round end as above and below
	.note_       = 16.f,
	.bars_       = Widgets::k_bars_compact,
	.bars_x_     = k_pill_width * .5f - k_pill_bars_margin - Widgets::bars_width(Widgets::k_bars_compact) * .5f,
	.bars_y_     = Widgets::k_page_height * .5f,
};

/// @brief Takes the parts out of the view that is about to stop. False when there are none.
bool pick_up();

/// @brief Puts the parts into `parent`, whose point (`center_x`, 0) is the island's middle at its top.
/// Parts that were picked up set off to their new places, others are created there.
void start(Object::Context& ctx, Object::Handle parent, float center_x, const Layout& layout);

/// @brief Moves the parts to other places in the same view.
void move(const Layout& layout);

/// @brief Lets picked up parts start exactly where they were seen last. Call once the new view stands.
void land();

/// @brief Destroys the parts, unless they were picked up for the next view.
void stop();

/// @brief Tells whether the parts are on the island.
[[nodiscard]] bool is_alive();

/// @brief Returns the node both parts hang on.
[[nodiscard]] Object::Handle get_root();

/// @brief Returns how far the artwork's right edge still is from where it belongs, to the right.
[[nodiscard]] float get_art_lag();

/// @brief Does refresh_cover() for the parts.
void refresh_artwork();

/// @brief Fades the parts in or out.
void show(bool is_shown, bool should_animate);

/// @brief Starts or stops listening to the sound.
void listen(bool should_listen);

/// @brief Moves the bars to the current sound, or lets them rest. True while they need another call.
bool update_bars(bool is_active);

}
