#pragma once

#include "app/views/panel.hpp"
#include "scene/context.hpp"

// The Apps page: a field, and below it the programs that fit what was typed. A sum gets its answer in grey.
namespace AppsView {

inline constexpr float k_width{Panel::k_width};
inline constexpr float k_radius{Panel::k_radius};

/// @brief Returns the page height, which follows the number of programs found.
[[nodiscard]] float get_height();

/// @brief The fonts of the page.
struct Fonts {
	FontHandle body_{};
	FontHandle caption_{};
};

/// @brief Builds the page; `on_leave` closes it once something was started.
void start(Object::Context& ctx, Object::Handle page, const Fonts& fonts, void (*on_leave)());

/// @brief Destroys the page.
void stop();

}
