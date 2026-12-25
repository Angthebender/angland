#pragma once

#include <string>

#include "app/views/music_parts.hpp"
#include "scene/context.hpp"
#include "utils/struct.hpp"

// The time. While music plays, the cover stands to its left and the date to its right.
namespace ClockView {

/// @brief Creates and starts the clock inside `page`, a zero-width group whose x is the page center.
/// `on_resize` runs when the time needs another width beside the music.
void start(Object::Context& ctx, Object::Handle page, FontHandle font, bool has_music, void (*on_resize)());

/// @brief Stops the clock and destroys its nodes.
void stop();

/// @brief Returns true between start and stop.
[[nodiscard]] bool is_alive();

/// @brief Makes room for the cover and shows the date, or shows only the time.
void set_music(bool has_music, bool should_animate);

/// @brief Shows what the plugins say now.
void refresh_plugins();

/// @brief Returns the plugin at `x`, or an empty string.
[[nodiscard]] std::string get_plugin_at(float x);

/// @brief Returns true if the time stands alone, with an empty margin around it.
[[nodiscard]] bool has_margin();

/// @brief Returns the width of the page in pixels.
[[nodiscard]] float get_width();

/// @brief Returns where the cover belongs. Usually the shared one of MusicParts is there.
[[nodiscard]] MusicParts::Layout get_cover_layout();

/// @brief Puts a cover of its own there, while the shared one is on another page.
void show_own_cover(bool is_shown);

/// @brief Shows the current artwork on its own cover, if it has one.
void refresh_own_cover();

/// @brief Returns what is not shared with the player, or an empty handle.
[[nodiscard]] Object::Handle get_rest();

}
