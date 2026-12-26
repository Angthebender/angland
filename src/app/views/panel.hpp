#pragma once

#include <algorithm>
#include <string_view>

#include "scene/context.hpp"
#include "utils/color.hpp"

// Tokens and parts shared by the open panels: Control Center, Wi-Fi, Bluetooth and the calendar (docs/DESIGN.md).
namespace Panel {

inline constexpr float k_width{372.f};
inline constexpr float k_radius{36.f};
inline constexpr float k_padding{16.f};
inline constexpr float k_content{k_width - 2.f * k_padding};
inline constexpr float k_gap{12.f};
inline constexpr float k_gap_small{8.f};

/// @brief Returns the corner radius that runs parallel to an outer corner `padding` pixels away.
[[nodiscard]] constexpr float inner_radius(float outer, float padding) {
	return std::max(outer - padding, 8.f);
}

inline constexpr float k_inner_radius{inner_radius(k_radius, k_padding)};
/// @brief Diameter of a round button; in the panel's corner it is concentric with it.
inline constexpr float k_button{2.f * k_inner_radius};

inline constexpr Color k_accent{"#0A84FF"};
inline constexpr Color k_green{"#30D158"};
inline constexpr Color k_red{"#FF453A"};
inline constexpr Color k_clear{1.f, 1.f, 1.f, 0.f};
inline constexpr Color k_fill{1.f, 1.f, 1.f, .1f};
inline constexpr Color k_fill_hover{1.f, 1.f, 1.f, .16f};
inline constexpr Color k_primary{1.f, 1.f, 1.f, .9f}; // full white glares on dark glass
inline constexpr Color k_secondary{1.f, 1.f, 1.f, .64f};
inline constexpr Color k_tertiary{1.f, 1.f, 1.f, .4f};

inline constexpr float k_chevron{12.f};
inline constexpr float k_press_scale{.97f};

/// @brief Creates a group that is as large as its laid out content.
Object::Handle make_box(Object::Context& ctx, Object::Handle parent, const Object::LayoutData& layout);

/// @brief Loads a strip of `frames` masks from the resource directory; `file` has no extension.
bool upload(Object::Context& ctx, Object::Handle image, std::string_view file, float size, int frames = 1);

/// @brief Creates an empty square image of a fixed size.
Object::Handle make_image(Object::Context& ctx, Object::Handle parent, float size);

/// @brief Creates an icon from glyph-icons/`file`.
Object::Handle
make_icon(Object::Context& ctx, Object::Handle parent, std::string_view file, float size, const Color& tint);

/// @brief How a button looks while nothing points at it.
enum class Style : uint8_t {
	Filled,
	Plain, // only visible under the pointer
};

/// @brief Creates a button with hover and press feedback that centers its content.
Object::Handle make_button(Object::Context& ctx,
	Object::Handle                          parent,
	const Frame&                            frame,
	float                                   radius,
	Style                                   style,
	Object::EventCallback                   on_click,
	uint32_t                                tag = 0);

/// @brief What a Plain button does by itself when the pointer comes and goes; for one that also listens to that.
void show_plain(Object::Context& ctx, const Object::Event& e);

/// @brief Creates the round button of a panel with one icon in it.
Object::Handle make_round_button(Object::Context& ctx,
	Object::Handle                                parent,
	std::string_view                              icon,
	float                                         icon_size,
	Object::EventCallback                         on_click);

/// @brief Shows a filled button as on or off.
void set_on(Object::Context& ctx, Object::Handle button, bool is_on, bool should_animate);

/// @brief Gives a button another color, for a state that is neither on nor off.
void set_color(Object::Context& ctx, Object::Handle button, const Color& color, bool should_animate);

/// @brief Creates the back button at the left end of a page's header.
Object::Handle make_back(Object::Context& ctx, Object::Handle parent, Object::EventCallback on_click);

/// @brief Creates a switch that is off.
Object::Handle make_switch(Object::Context& ctx, Object::Handle parent, Object::EventCallback on_click);

/// @brief Slides the knob of a switch.
void set_switch(Object::Context& ctx, Object::Handle track, bool is_on, bool should_animate);

/// @brief Height of make_action().
inline constexpr float k_action{32.f};

/// @brief Creates a capsule with a label in it and returns the label; its parent is the button.
Object::Handle make_action(Object::Context& ctx,
	Object::Handle                          parent,
	float                                   width,
	FontHandle                              font,
	const Color&                            color,
	std::string_view                        label,
	Object::EventCallback                   on_click);

/// @brief Two centered lines that say why a page has nothing to show.
struct Note {
	Object::Handle box_{}, title_{}, text_{};
};

/// @brief Creates a hidden note that takes all the height its parent's layout leaves.
Note make_note(Object::Context& ctx, Object::Handle parent, FontHandle title_font, FontHandle text_font);

/// @brief Fills it; without a title it is hidden.
void set_note(Object::Context& ctx, const Note& note, std::string_view title, std::string_view text);

}
