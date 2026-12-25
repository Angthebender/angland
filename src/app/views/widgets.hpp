#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

#include "scene/context.hpp"
#include "utils/color.hpp"
#include "utils/struct.hpp"

// Building blocks shared by the collapsed pages.
namespace Widgets {

inline constexpr float k_page_height{38.f};
inline constexpr float k_page_min_width{220.f};
inline constexpr float k_page_max_width{640.f};
/// @brief The same while a ball rests beside the pill: both still fit into the surface.
inline constexpr float k_page_max_width_with_ball{528.f};

/// @brief Returns the widest a page may be now.
[[nodiscard]] float get_page_max_width();

/// @brief Leaves room for a ball from the next page on, or no longer.
void reserve_ball(bool is_reserved);

/// @brief How wide the bars of a visualizer are, how far apart and how tall at most.
struct BarStyle {
	float width_{}; // also the height of a silent bar: a dot
	float gap_{};
	float max_{};

	/// @brief Returns what to add to a whole pixel for the middle of the bars, so that they begin and end on one.
	[[nodiscard]] constexpr float get_nudge() const { return static_cast<int>(width_) % 2 == 0 ? 0.f : .5f; }
};

inline constexpr size_t   k_bar_count{8};
inline constexpr BarStyle k_bars_compact{2.f, 2.f, 18.f};
inline constexpr BarStyle k_bars_expanded{3.f, 3.f, 27.f};

/// @brief Returns the width of a visualizer.
[[nodiscard]] constexpr float bars_width(const BarStyle& style) {
	constexpr auto count{static_cast<float>(k_bar_count)};
	return count * style.width_ + (count - 1.f) * style.gap_;
}

/// @brief The audio visualizer: height shows each band's energy, color how loud the music is.
struct Bars {
	Object::Handle                          group_{}; // without a size, at the middle of the bars
	std::array<Object::Handle, k_bar_count> bars_{};
	BarStyle                                style_{};
	float                                   reach_{};          // tallest bar now, on its way to style_.max_
	float                                   presence_{};       // 0 resting dots, 1 fully driven by the sound
	bool                                    is_settled_{true}; // resting, or on the way, because nothing plays
};

/// @brief A counting number, one cell per character, all digits equally wide, so nothing shifts while it counts.
struct Digits {
	Object::Handle                 group_{};
	std::array<Object::Handle, 10> cells_{};
	FontHandle                     font_{};
	std::string                    shown_{};
	float                          digit_width_{};
	bool                           is_trailing_{}; // grows to the left from its right edge
};

/// @brief Where a piece of text has ink, as distances below the top of its line.
struct Ink {
	float top_{};
	float bottom_{};
};

/// @brief Returns a centered row layout.
[[nodiscard]] Object::LayoutData row(float spacing);

/// @brief Creates an empty text node with a font and color.
Object::Handle make_text(Object::Context& ctx, Object::Handle parent, FontHandle font, const Color& color);

/// @brief Returns the vertical ink extent of `sample`, for lining text up by what is visible.
[[nodiscard]] Ink get_ink(FontHandle font, std::string_view sample);

/// @brief Creates an empty number. Its group's origin is the top left, or top right if trailing, of the line.
[[nodiscard]] Digits make_digits(Object::Context& ctx, Object::Handle parent, FontHandle font, bool is_trailing);

/// @brief Shows digits, ':' and '-' (drawn as a true minus); only cells that changed are drawn again.
void set_digits(Object::Context& ctx, Digits& digits, std::string_view text);

/// @brief Returns the width `text` takes in `digits`; every digit counts the same.
[[nodiscard]] float digits_width(const Digits& digits, std::string_view text);

/// @brief Uploads the current cover into `image`, hiding it when there is none.
void refresh_art(Object::Context& ctx, Object::Handle image);

/// @brief Creates a visualizer, resting as dots, around (center_x, center_y).
[[nodiscard]] Bars make_bars(
	Object::Context& ctx, Object::Handle parent, const BarStyle& style, float center_x, float center_y);

/// @brief Changes the style; animated, the bars move apart and get thicker, or the other way round.
void shape_bars(Object::Context& ctx, Bars& bars, const BarStyle& style, bool should_animate);

/// @brief Moves the bars to the current sound, or lets them settle to dots when not active.
/// Returns true while they need another call to keep moving; false means they are at rest.
bool set_bars(Object::Context& ctx, Bars& bars, bool is_active);

/// @brief Starts or stops this caller's use of the audio spectrum; capture runs while anyone holds it.
void hold_spectrum(bool& is_holding, bool should_hold);

/// @brief Sets a property, either with a spring or immediately.
void move_to(Object::Context& ctx, Object::Handle h, Prop p, float value, bool should_animate);

/// @brief Cuts UTF-8 text to `max_width` pixels, ending it with an ellipsis.
[[nodiscard]] std::string elide(std::string_view text, FontHandle font, float max_width);

/// @brief Local time as the clock shows it, following the 12/24h setting.
[[nodiscard]] std::string format_time(std::chrono::system_clock::time_point time = std::chrono::system_clock::now());
[[nodiscard]] std::string format_time(std::chrono::local_seconds time);
}
