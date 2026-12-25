#pragma once

#include "app/views/panel.hpp"
#include "scene/context.hpp"
#include "utils/struct.hpp"

// The pictures of the wallpaper folder. A click puts one on the screens, and the page stays open to try the next.
// The folder at the top opens a list of folders to take the pictures from.
namespace WallpaperView {

inline constexpr float k_width{Panel::k_width};
inline constexpr float k_radius{Panel::k_radius};

struct Fonts {
	FontHandle title_{};
	FontHandle body_{};
	FontHandle caption_{};
};

/// @brief Returns the height of the page as it is now.
[[nodiscard]] float get_height();

/// @brief Builds the page and begins to load the pictures; `on_back` runs when the back button is clicked.
void start(Object::Context& ctx, Object::Handle page, const Fonts& fonts, void (*on_back)());

/// @brief Builds the page again and fits the island to it.
void refresh();

/// @brief Destroys the page and frees the pictures.
void stop();

}
