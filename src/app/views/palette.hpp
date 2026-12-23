#pragma once

#include "utils/color.hpp"

// The orange tokens of docs/DESIGN.md, section 5. The other colors are in panel.hpp.
namespace Palette {

inline constexpr Color k_orange{"#FF9F0A"};
inline constexpr Color k_orange_soft{1.f, .624f, .039f, .3f}; // behind or around something orange
inline constexpr Color k_on_orange{0.f, 0.f, 0.f, .85f};      // white would be unreadable on orange

}
