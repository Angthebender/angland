#pragma once

#include "utils/color.hpp"

// The color tokens of docs/DESIGN.md, sections 4 and 5.
namespace Palette {

inline constexpr Color k_green{.188f, .82f, .345f, 1.f};
inline constexpr Color k_orange{1.f, .624f, .039f, 1.f};
inline constexpr Color k_orange_soft{1.f, .624f, .039f, .3f}; // behind or around something orange
inline constexpr Color k_red{1.f, .271f, .227f, 1.f};

inline constexpr Color k_fill{1.f, 1.f, 1.f, .1f};
inline constexpr Color k_fill_hover{1.f, 1.f, 1.f, .16f};

inline constexpr Color k_secondary{1.f, 1.f, 1.f, .64f};
inline constexpr Color k_on_orange{0.f, 0.f, 0.f, .85f}; // white would be unreadable on orange

}
