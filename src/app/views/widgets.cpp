#include "app/views/widgets.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <format>
#include <numeric>
#include <utility>

#include "app/settings.hpp"
#include "backend/sysinfo/spectrum.hpp"
#include "graphics/text.hpp"
#include "music/media.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_art_radius{7.f};

constexpr Timing k_bar_settle{250.f, Ease::OutCubic};
constexpr Color  k_bar_rest{1.f, 1.f, 1.f, .4f};
constexpr float  k_presence_step{.2f};  // per frame at 30 fps: dots wake up over 150 ms
constexpr float  k_color_spread{.04f};  // a bar shifts up to half of this either way along the ramp
constexpr float  k_reach_step{.25f};    // per frame at 30 fps, the share of the way to another style's height
// The bass is in the middle and the highs are outside, with a slight center emphasis, so the bars read as one shape.
constexpr array<size_t, Widgets::k_bar_count> k_bar_band{5, 3, 1, 0, 2, 4, 6};
constexpr array<float, Widgets::k_bar_count>  k_bar_weight{.72f, .84f, .94f, 1.f, .94f, .84f, .72f};

static_assert(Widgets::k_bar_count == SysInfo::Spectrum::k_bands, "one spectrum band per bar");

bool is_ball_reserved{};

struct RampStop {
	float at_{};
	Color color_{};
};

// Loudness ramp, DESIGN section 8: white when quiet, green at a normal level, red only for loud peaks.
constexpr array<RampStop, 5> k_ramp{{
	{.42f, Color{"#FFFFFF"}},
	{.60f, Color{"#30D158"}},
	{.92f, Color{"#30D158"}},
	{.97f, Color{"#FF453A"}},
	{1.f, Color{"#FF453A"}},
}};

[[nodiscard]] float to_linear(float v) {
	return v <= .04045f ? v / 12.92f : pow((v + .055f) / 1.055f, 2.4f);
}

[[nodiscard]] float to_srgb(float v) {
	return v <= .0031308f ? v * 12.92f : 1.055f * pow(v, 1.f / 2.4f) - .055f;
}

// Mixes in linear light and keeps the strongest channel as strong as the ends are: halfway between green and red
// both are dim, which looks brown. This way it passes through a clear gold.
[[nodiscard]] Color mix(const Color& from, const Color& to, float t) {
	array<float, 3> a{}, b{}, c{};
	for(size_t i{}; i < c.size(); ++i) {
		a[i] = to_linear(from[i]);
		b[i] = to_linear(to[i]);
		c[i] = lerp(a[i], b[i], t);
	}
	const float k{lerp(ranges::max(a), ranges::max(b), t) / max(ranges::max(c), 1e-4f)};
	const auto  channel = [&](size_t i) { return clamp(to_srgb(c[i] * k), 0.f, 1.f); };
	return {channel(0), channel(1), channel(2), lerp(from[3], to[3], t)};
}

[[nodiscard]] Color loudness_color(float loudness) {
	const float v{clamp(loudness, k_ramp.front().at_, k_ramp.back().at_)};
	size_t      i{1};
	while(i + 1 < k_ramp.size() && v > k_ramp[i].at_)
		++i;
	const RampStop& a{k_ramp[i - 1]};
	const RampStop& b{k_ramp[i]};
	return mix(a.color_, b.color_, (v - a.at_) / (b.at_ - a.at_));
}

[[nodiscard]] string cell_text(char c) {
	return c == '-' ? string{"−"} : string{c};
}

[[nodiscard]] float cell_width(const Widgets::Digits& digits, char c) {
	return c >= '0' && c <= '9' ? digits.digit_width_ : round(Text::draw(cell_text(c), digits.font_).advance_x_);
}

[[nodiscard]] float ink_center(FontHandle font, string_view sample) {
	const Widgets::Ink ink{Widgets::get_ink(font, sample)};
	return (ink.top_ + ink.bottom_) * .5f;
}

// Whole pixels above and below the circle, so a bar's ends are as sharp as its sides.
[[nodiscard]] float bar_height(float share, float reach) {
	return Widgets::k_bar_width + 2.f * round(max(share, 0.f) * (reach - Widgets::k_bar_width) * .5f);
}

[[nodiscard]] float bar_x(const Widgets::BarStyle& style, size_t i) {
	const float slot{static_cast<float>(i) - static_cast<float>(Widgets::k_bar_count - 1) * .5f};
	return slot * (Widgets::k_bar_width + style.gap_) - Widgets::k_bar_width * .5f;
}

[[nodiscard]] bool is_bar_shown(const Widgets::BarStyle& style, size_t i) {
	const size_t hidden{(Widgets::k_bar_count - style.count_) / 2}; // on each side
	return i >= hidden && i < Widgets::k_bar_count - hidden;
}

void settle_bars(Object::Context& ctx, const Widgets::Bars& bars) {
	for(const Handle bar : bars.bars_) {
		const float h{ctx.get_anim_target(bar, Prop::H).value_or(ctx.get_frame(bar).height_)};
		if(h == Widgets::k_bar_width)
			continue; // resting, or on the way
		const auto to = [&](Prop p, float v) {
			ctx.animate(Object::TAnimDesc{.h_ = bar, .to_ = v, .t_ = k_bar_settle, .delay_ = 0.f, .p_ = p});
		};
		to(Prop::H, Widgets::k_bar_width);
		to(Prop::Y, Widgets::k_bar_width * -.5f);
		to(Prop::ColorR, k_bar_rest[0]);
		to(Prop::ColorG, k_bar_rest[1]);
		to(Prop::ColorB, k_bar_rest[2]);
		to(Prop::ColorA, k_bar_rest[3]);
	}
}

}

namespace Widgets {

Object::LayoutData row(float spacing) {
	Object::LayoutData l{};
	l.dir_     = Object::Direction::Row;
	l.spacing_ = spacing;
	l.align_   = Object::Alignment::Center;
	l.justify_ = Object::Justify::Center;
	return l;
}

Handle make_text(Object::Context& ctx, Handle parent, FontHandle font, const Color& color) {
	return ctx.create_text(parent, {.font_ = font, .color_ = color});
}

Ink get_ink(FontHandle font, string_view sample) {
	const Text::Bitmap b{Text::draw(sample, font)};
	const float        top{Text::get_metrics(font).ascender_ + static_cast<float>(b.offset_y_)};
	return {.top_ = top, .bottom_ = top + static_cast<float>(b.height_)};
}

Digits make_digits(Object::Context& ctx, Handle parent, FontHandle font, bool is_trailing) {
	Digits d{.font_ = font, .is_trailing_ = is_trailing};
	d.group_ = ctx.create_group(parent, {.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = 0.f});
	for(Handle& cell : d.cells_)
		cell = make_text(ctx, d.group_, font, Color::k_white);
	for(const char c : string_view{"0123456789"})
		d.digit_width_ = max(d.digit_width_, round(Text::draw({&c, 1}, font).advance_x_));
	return d;
}

void set_digits(Object::Context& ctx, Digits& digits, string_view text) {
	text = text.substr(0, digits.cells_.size());
	if(text == digits.shown_)
		return;

	// Cells are counted from the fixed edge, so a digit keeps its cell when the text gets shorter.
	const auto char_at = [&](string_view s, size_t cell) {
		if(cell >= s.size())
			return '\0';
		return digits.is_trailing_ ? s[s.size() - 1 - cell] : s[cell];
	};
	float edge{};
	for(size_t i{}; i < digits.cells_.size(); ++i) {
		const Handle cell{digits.cells_[i]};
		const char   c{char_at(text, i)};
		ctx.set_visible(cell, c != '\0');
		if(c == '\0')
			continue;
		if(c != char_at(digits.shown_, i))
			ctx.text(cell).set_text(cell_text(c));
		const float w{cell_width(digits, c)};
		const float left{digits.is_trailing_ ? -edge - w : edge};
		// A colon stands on the baseline; between digits it belongs at their middle.
		const float raise{c == ':' ? round(ink_center(digits.font_, ":") - ink_center(digits.font_, "0")) : 0.f};
		ctx.set_pos(cell, left + (w - ctx.text(cell).get_texture_width()) * .5f, -raise);
		edge += w;
	}
	digits.shown_ = text;
}

float digits_width(const Digits& digits, string_view text) {
	return accumulate(text.begin(), text.end(), 0.f, [&](float w, char c) { return w + cell_width(digits, c); });
}

Handle make_art(Object::Context& ctx, Handle parent, const Frame& frame, const Color& placeholder) {
	const Handle box{
		ctx.create_rect(parent, Object::RectDesc{.frame_ = frame, .color_ = placeholder, .radius_ = k_art_radius}),};
	const Handle art{ctx.create_image(box,
			Object::ImageDesc{
				.frame_   = {.x_ = 0.f, .y_ = 0.f, .width_ = frame.width_, .height_ = frame.height_},
				.texture_ = {},
				.radius_  = k_art_radius,
			}),
	};
	ctx.set_size_mode(art, Object::Axis::Horizontal, Object::SizeMode::Fixed);
	ctx.set_size_mode(art, Object::Axis::Vertical, Object::SizeMode::Fixed);
	return art;
}

void refresh_art(Object::Context& ctx, Handle image) {
	const Image::Pixels* const p{Media::get_artwork()};
	// Without a cover the node is only hidden, so the next cover can reuse its GPU image.
	ctx.set_visible(image, p != nullptr);
	if(p)
		ctx.image(image).set_pixels(p->width_, p->height_, p->format_, p->data_);
}

Bars make_bars(Object::Context& ctx, Handle parent, const BarStyle& style, float center_x, float center_y) {
	Bars bars{};
	bars.group_ = ctx.create_group(parent, {.x_ = center_x, .y_ = center_y, .width_ = 0.f, .height_ = 0.f});
	for(Handle& bar : bars.bars_)
		bar = ctx.create_rect(bars.group_,
			Object::RectDesc{
				.frame_  = {.x_ = 0.f, .y_ = k_bar_width * -.5f, .width_ = k_bar_width, .height_ = k_bar_width},
				.color_  = k_bar_rest,
				.radius_ = k_bar_width * .5f,
			});
	shape_bars(ctx, bars, style, false);
	return bars;
}

void shape_bars(Object::Context& ctx, Bars& bars, const BarStyle& style, bool should_animate) {
	bars.style_ = style;
	if(!should_animate)
		bars.reach_ = style.max_;
	for(size_t i{}; i < bars.bars_.size(); ++i) {
		const Handle bar{bars.bars_[i]};
		const float  opacity{is_bar_shown(style, i) ? 1.f : 0.f};
		move_to(ctx, bar, Prop::X, bar_x(style, i), should_animate);
		if(should_animate) {
			ctx.animate(Object::TAnimDesc{
				.h_ = bar, .to_ = opacity, .t_ = Timings::k_smooth, .delay_ = 0.f, .p_ = Prop::Opacity});
			continue;
		}
		ctx.cancel_animation(bar, Prop::Opacity);
		ctx.set_opacity(bar, opacity);
	}
}

bool set_bars(Object::Context& ctx, Bars& bars, bool is_active) {
	if(!is_active) {
		bars.is_settled_ = true;
		bars.reach_      = bars.style_.max_;
		settle_bars(ctx, bars);
		return false;
	}

	if(exchange(bars.is_settled_, false)) {
		for(const Handle bar : bars.bars_)
			for(const Prop p : {Prop::H, Prop::Y, Prop::ColorR, Prop::ColorG, Prop::ColorB, Prop::ColorA})
				ctx.cancel_animation(bar, p);
		// Music may resume before the bars have settled: go on from the height they have.
		const float tallest{ctx.get_frame(bars.bars_[k_bar_count / 2]).height_};
		bars.presence_ = clamp((tallest - k_bar_width) / (bars.style_.max_ - k_bar_width), 0.f, 1.f);
	}

	const auto  levels{SysInfo::Spectrum::get_levels()};
	const float loudness{SysInfo::Spectrum::get_loudness()};
	const bool  is_silent{SysInfo::Spectrum::is_silent()}; // a muted player rests like a paused one
	bars.presence_ = clamp(bars.presence_ + (is_silent ? -k_presence_step : k_presence_step), 0.f, 1.f);
	bars.reach_    = lerp(bars.reach_, bars.style_.max_, k_reach_step);
	for(size_t i{}; i < bars.bars_.size(); ++i) {
		const Handle bar{bars.bars_[i]};
		const float  level{levels[k_bar_band[i]] * k_bar_weight[i]};
		const float  height{bar_height(level * bars.presence_, bars.reach_)};
		const Color  color{mix(k_bar_rest, loudness_color(loudness + (level - .5f) * k_color_spread), bars.presence_)};
		if(height == ctx.get_frame(bar).height_ && color == ctx.rect(bar).get_color())
			continue;
		ctx.set_size(bar, k_bar_width, height);
		ctx.set_pos(bar, ctx.get_frame(bar).x_, height * -.5f);
		ctx.rect(bar).set_color(color);
	}
	return !is_silent || bars.presence_ > 0.f;
}

void hold_spectrum(bool& is_holding, bool should_hold) {
	static size_t holders{};
	if(is_holding == should_hold)
		return;
	is_holding = should_hold;
	if(should_hold) {
		if(holders++ == 0)
			SysInfo::Spectrum::start();
	} else if(--holders == 0) {
		SysInfo::Spectrum::stop();
	}
}

void move_to(Object::Context& ctx, Handle h, Prop p, float value, bool should_animate) {
	if(should_animate) {
		ctx.animate(Object::SAnimDesc{.h_ = h, .to_ = value, .s_ = Springs::k_smooth, .delay_ = 0.f, .p_ = p});
		return;
	}
	ctx.cancel_animation(h, p);
	ctx.set_prop(h, p, value);
}

float get_page_max_width() {
	return is_ball_reserved ? k_page_max_width_with_ball : k_page_max_width;
}

void reserve_ball(const bool is_reserved) {
	is_ball_reserved = is_reserved;
}

string elide(string_view text, FontHandle font, float max_width) {
	if(Text::draw(text, font).advance_x_ <= max_width)
		return string{text};

	const auto cut = [text](size_t end) {
		while(end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
			--end;
		while(end > 0 && text[end - 1] == ' ')
			--end;
		return format("{}…", text.substr(0, end));
	};
	size_t low{};
	size_t high{text.size() - 1};
	while(low < high) {
		const size_t mid{(low + high + 1) / 2};
		if(Text::draw(cut(mid), font).advance_x_ <= max_width)
			low = mid;
		else
			high = mid - 1;
	}
	return cut(low);
}

string format_time(const chrono::system_clock::time_point time) {
	return format_time(chrono::floor<chrono::seconds>(chrono::current_zone()->to_local(time)));
}

string format_time(const chrono::local_seconds time) {
	const bool is_24_h{Settings::get_settings().is_24h_};
	string     s{is_24_h ? format("{:%H:%M}", time) : format("{:%I:%M %p}", time)};
	if(!is_24_h) {
		if(s.front() == '0')
			s.erase(0, 1);
		ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	}
	return s;
}
}
