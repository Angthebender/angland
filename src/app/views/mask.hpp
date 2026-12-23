#pragma once

#include <cstdint>
#include <string_view>

#include "graphics/texture.hpp"
#include "utils/page_allocator.hpp"
#include "utils/struct.hpp"

/// @brief Several texts and dots drawn into one coverage texture: a node for each would cost a texture and a draw
/// call each. Sizes are logical pixels.
class Mask {
public:
	/// @brief Which point of a text its x stands for.
	enum class Anchor : uint8_t {
		Left,
		Center,
		Right,
	};

	Mask(float width, float height, float scale);

	/// @brief Draws a line whose box is centered on `middle`; `opacity` dims it against the rest.
	void draw_text(std::string_view text, FontHandle font, float x, float middle, Anchor anchor, float opacity = 1.f);

	/// @brief Draws a filled circle.
	void draw_dot(float x, float y, float radius);

	/// @brief Uploads the result.
	[[nodiscard]] Texture finish() const;

private:
	int                 width_{};
	int                 height_{};
	float               scale_{};
	PageVector<uint8_t> pixels_{};

	[[nodiscard]] int      to_pixels(float v) const;
	[[nodiscard]] uint8_t& at(int x, int y) { return pixels_[static_cast<size_t>(y) * static_cast<size_t>(width_) + static_cast<size_t>(x)]; }
};
