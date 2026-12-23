#pragma once

#include "app/drop_motion.hpp"
#include "scene/context.hpp"

// A second activity next to the pill: a drop that leaves it, opens into a panel below, rests as a ball at its right end,
// and melts back into it. Whoever uses it only fills the panel and the ball and says where the drop should be.
namespace Drop {

/// @brief Creates the drop as a neighbor of `pill` in `root`; `on_click` runs when the ball or the panel's own
/// background is clicked.
void init(Object::Context& ctx, Object::Handle root, Object::Handle pill, void (*on_click)(const Object::Event&));

/// @brief Frees everything in the drop; call before the renderer goes.
void shutdown();

/// @brief Lets the drop out, or grows the ball, into a panel under the pill; also changes the size of an open one.
void open(float width, float height, float radius);

/// @brief Lets the drop out to, or shrinks the panel to, a ball at the right end of the pill.
void rest();

/// @brief Takes the drop back into the pill.
void absorb();

/// @brief Takes it back without showing it, for when nobody sees the island.
void reset();

/// @brief Returns where the drop is or is heading.
[[nodiscard]] DropMotion::Place get_place();

/// @brief Returns true while the drop or the edge it left is moving.
[[nodiscard]] bool is_moving();

/// @brief Returns true unless the drop is one with the pill.
[[nodiscard]] bool is_out();

/// @brief Returns the parent for the panel's content, of the size given to open(). It is shown once there is room.
[[nodiscard]] Object::Handle get_panel();

/// @brief Returns the parent for the ball's content, DropMotion::k_ball wide and high.
[[nodiscard]] Object::Handle get_ball();

/// @brief Moves the drop by `dt_ms` and next to where the pill is now. Call after the layout, which it may ask for again.
void follow(float dt_ms);

/// @brief Returns pill and drop as they are drawn, in surface coordinates.
[[nodiscard]] const Liquid::Pair& get_pair();

/// @brief Returns where the pointer meets the drop once it has arrived beside `pill`; empty if it is inside.
[[nodiscard]] Frame get_target(const Frame& pill);

}
