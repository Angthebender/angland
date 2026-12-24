#include "app/views/mask.hpp"

#include <algorithm>
#include <cmath>

#include "graphics/text.hpp"

using namespace std;

Mask::Mask(float width, float height, float scale) :
	scale_{scale} {
	width_  = to_pixels(width);
	height_ = to_pixels(height);
	pixels_.resize(static_cast<size_t>(width_) * static_cast<size_t>(height_));
}

int Mask::to_pixels(float v) const {
	return static_cast<int>(lround(v * scale_));
}

void Mask::draw_text(string_view text, FontHandle font, float x, float middle, Anchor anchor, float opacity) {
	if(text.empty())
		return;
	const Text::Metrics metrics{Text::get_metrics(font)};
	const Text::Bitmap  ink{Text::draw(text, font, scale_)};
	const int           ink_width{static_cast<int>(ink.width_)};
	const float         share{anchor == Anchor::Left ? 0.f : anchor == Anchor::Center ? .5f : 1.f};
	const int           left{to_pixels(x - static_cast<float>(ink_width) / scale_ * share)};
	const int           top{to_pixels(middle + (metrics.ascender_ - metrics.descender_) / 2.f) + ink.offset_y_};
	for(int row{max(0, -top)}; row < static_cast<int>(ink.height_) && top + row < height_; ++row)
		for(int column{max(0, -left)}; column < ink_width && left + column < width_; ++column) {
			const uint8_t coverage{ink.pixels_[static_cast<size_t>(row) * ink.stride_ + static_cast<size_t>(column)]};
			uint8_t&      pixel{at(left + column, top + row)};
			pixel = max(pixel, static_cast<uint8_t>(static_cast<float>(coverage) * opacity));
		}
}

void Mask::draw_dot(float x, float y, float radius) {
	const float center_x{x * scale_}, center_y{y * scale_}, r{radius * scale_};
	for(int row{max(0, static_cast<int>(center_y - r) - 1)};
		row <= min(height_ - 1, static_cast<int>(center_y + r) + 1);
		++row)
		for(int column{max(0, static_cast<int>(center_x - r) - 1)};
			column <= min(width_ - 1, static_cast<int>(center_x + r) + 1);
			++column) {
			const float distance{
				hypot(static_cast<float>(column) + .5f - center_x, static_cast<float>(row) + .5f - center_y)};
			at(column, row) = max(at(column, row), static_cast<uint8_t>(clamp(r - distance + .5f, 0.f, 1.f) * 255.f));
		}
}

Texture Mask::finish() const {
	Texture texture{};
	texture.upload(width_, height_, Texture::Format::R8, pixels_);
	texture.set_scale(scale_);
	return texture;
}
