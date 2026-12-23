#include "app/views/digits.hpp"

#include <algorithm>
#include <cmath>

#include "app/views/widgets.hpp"
#include "graphics/text.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_colon_lift{.07f}; // of the line height: a colon between digits stands higher than in a sentence

bool is_digit(const char c) {
	return c >= '0' && c <= '9';
}

}

Digits::Metrics Digits::measure(const FontHandle font) {
	const auto widest = [font](string_view characters) {
		float width{};
		for(size_t i{}; i < characters.size(); ++i)
			width = max(width, Text::draw(characters.substr(i, 1), font).advance_x_);
		return width;
	};
	const Text::Metrics line{Text::get_metrics(font)};
	return {.digit_ = widest("0123456789"), .mark_ = widest(":."), .height_ = line.ascender_ + line.descender_};
}

float Digits::get_width(const string_view text, const Metrics& metrics) {
	const auto digits{static_cast<float>(ranges::count_if(text, is_digit))};
	return ceil(digits * metrics.digit_ + (static_cast<float>(text.size()) - digits) * metrics.mark_);
}

void Digits::start(Object::Context& ctx, const Handle parent, const FontHandle font, const Metrics& metrics, const Color& color) {
	stop();
	ctx_     = &ctx;
	font_    = font;
	metrics_ = metrics;
	color_   = color;
	box_     = ctx.create_group(parent, {.width_ = 0.f, .height_ = metrics.height_});
	ctx.set_layout(box_, Widgets::row(0.f));
}

void Digits::stop() {
	box_ = {};
	text_.clear();
	cells_.clear();
	glyphs_.clear();
}

void Digits::set_text(const string_view text) {
	if(!box_ || text == text_)
		return;
	if(text.size() != text_.size()) {
		for(const Handle cell : cells_)
			ctx_->destroy(cell);
		cells_.clear();
		glyphs_.clear();
		text_.assign(text.size(), '\0');
		for(size_t i{}; i < text.size(); ++i) {
			cells_.push_back(ctx_->create_group(box_, {.width_ = 0.f, .height_ = metrics_.height_}));
			glyphs_.push_back(Widgets::make_text(*ctx_, cells_.back(), font_, color_));
		}
	}
	for(size_t i{}; i < text.size(); ++i) {
		if(text[i] == text_[i])
			continue;
		if(is_digit(text[i]) != is_digit(text_[i]) || text_[i] == '\0') {
			Object::LayoutData centered{Widgets::row(0.f)};
			if(text[i] == ':')
				centered.padding_.bottom_ = 2.f * k_colon_lift * metrics_.height_;
			ctx_->set_layout(cells_[i], centered);
			ctx_->set_size(cells_[i], is_digit(text[i]) ? metrics_.digit_ : metrics_.mark_, metrics_.height_);
		}
		ctx_->text(glyphs_[i]).set_text(text.substr(i, 1));
	}
	text_ = text;
	ctx_->set_size(box_, get_width(text_, metrics_), metrics_.height_);
}

void Digits::set_color(const Color& color) {
	color_ = color;
	for(const Handle glyph : glyphs_)
		ctx_->text(glyph).set_color(color);
}
