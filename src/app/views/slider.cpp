#include "app/views/slider.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "app/views/panel.hpp"
#include "scene/animation.hpp"

using namespace std;
using Object::EventType;
using Object::Handle;

namespace {

constexpr float k_max_stretch{14.f};
constexpr float k_give{.55f};                    // how much of the first pixels past the end the bar follows
constexpr float k_thinning{7.f / k_max_stretch}; // height lost per pixel stretched
constexpr float k_grab_reach{12.f};              // a press this close to the end of the fill holds it, without a jump
constexpr float k_caught_up{1.f};                // the fill counts as under the pointer from this distance on
constexpr float k_scroll_range{300.f};           // scroll distance that covers the whole bar
constexpr float k_scroll_push{34.f};             // stretching speed per pixel scrolled past the end
constexpr float k_max_push{500.f};

constexpr float k_glyph{24.f};
constexpr float k_glyph_inset{10.f};
constexpr Color k_fill_color{1.f, 1.f, 1.f, .76f};
constexpr Color k_fill_dimmed{1.f, 1.f, 1.f, .4f};
constexpr Color k_glyph_on_fill{"#1C1C1E"};
constexpr float k_disabled_opacity{.4f};

float resist(float distance) {
	const float d{distance * k_give};
	return d * k_max_stretch / (d + k_max_stretch);
}

int to_percent(float level) {
	return static_cast<int>(lround(level * 100.f));
}

}

void Slider::start(Object::Context& ctx, Handle parent, const Desc& desc) {
	ctx_  = &ctx;
	desc_ = desc;

	const Frame frame{.width_ = desc.width_, .height_ = desc.height_};
	// The box keeps its place in the page while the bar inside it stretches.
	box_   = ctx.create_group(parent, frame);
	track_ = ctx.create_rect(box_,
		Object::RectDesc{.frame_ = frame, .color_ = Panel::k_fill_hover, .radius_ = desc.height_ / 2.f});
	ctx.set_clip(track_, true);
	ctx.on(track_,
		EventType::Press | EventType::Release | EventType::DragStart | EventType::Drag | EventType::DragEnd |
			EventType::HoverLeave,
		Object::EventCallback::bind<&Slider::on_pointer>(*this));
	ctx.on(track_, EventType::Scroll, Object::EventCallback::bind<&Slider::on_scroll>(*this));

	// Two glyphs in the same place, the dark one cut off with the fill, so it changes color exactly at the fill's end.
	const auto make_glyph = [&ctx](Handle at, const Color& tint) {
		const Handle h{Panel::make_image(ctx, Panel::make_box(ctx, at, {}), k_glyph)};
		ctx.image(h).set_tint(tint);
		return h;
	};
	glyph_ = make_glyph(track_, Panel::k_primary);
	fill_  = ctx.create_rect(track_, Object::RectDesc{.frame_ = {.height_ = desc.height_}, .color_ = k_fill_color});
	ctx.set_size_mode(fill_, Object::Axis::Vertical, Object::SizeMode::Grow);
	ctx.set_clip(fill_, true);
	glyph_filled_ = make_glyph(fill_, k_glyph_on_fill);

	// Layout keeps the glyphs in the middle while the bar gets thinner. The spacing takes the fill back to the left end.
	const Object::Insets padding{.left_ = k_glyph_inset};
	ctx.set_layout(track_,
		{.padding_ = padding, .spacing_ = -(k_glyph_inset + k_glyph), .align_ = Object::Alignment::Center});
	ctx.set_layout(fill_, {.padding_ = padding, .align_ = Object::Alignment::Center});
}

void Slider::stop() {
	ctx_ = nullptr;
	box_ = track_ = fill_ = glyph_ = glyph_filled_ = {};
	level_   = 0.f;
	percent_.reset();
	is_held_    = false;
	is_enabled_ = true;
}

float Slider::get_fill_width() const {
	// A full bar reaches past its end, so stretching never uncovers the track.
	return level_ >= 1.f ? desc_.width_ + 2.f * k_max_stretch : level_ * desc_.width_;
}

void Slider::set_level(float level, bool should_animate) {
	level_   = clamp(level, 0.f, 1.f);
	percent_ = to_percent(level_);
	const float width{get_fill_width()};
	if(should_animate) {
		ctx_->animate(
			Object::SAnimDesc{.h_ = fill_, .to_ = width, .s_ = Springs::k_press, .delay_ = 0.f, .p_ = Prop::W});
		return;
	}
	ctx_->cancel_animation(fill_, Prop::W);
	ctx_->set_prop(fill_, Prop::W, width);
}

void Slider::set_glyph(string_view file, int frames, float center_y) {
	const float lift{(center_y - .5f) * k_glyph * 2.f};
	const float last{static_cast<float>(frames - 1) / static_cast<float>(frames)};
	for(const Handle h : {glyph_, glyph_filled_}) {
		if(!Panel::upload(*ctx_, h, file, k_glyph, frames))
			continue;
		ctx_->image(h).set_uv({.u0_ = last, .v0_ = 0.f, .u1_ = 1.f, .v1_ = 1.f});
		ctx_->set_layout(ctx_->parent(h), {.padding_ = {.bottom_ = lift}});
	}
}

void Slider::set_dimmed(bool is_dimmed) {
	ctx_->rect(fill_).set_color(is_dimmed ? k_fill_dimmed : k_fill_color);
}

void Slider::set_enabled(bool is_enabled) {
	if(is_enabled_ == is_enabled)
		return;
	is_enabled_ = is_enabled;
	is_held_    = is_held_ && is_enabled;
	ctx_->set_opacity(box_, is_enabled ? 1.f : k_disabled_opacity);
	if(!is_enabled)
		stretch(0.f, Springs::k_rubber, 0.f);
}

void Slider::change(float level, bool should_animate) {
	const auto before{percent_};
	set_level(level, should_animate);
	if(percent_ != before && desc_.on_change_)
		desc_.on_change_(static_cast<float>(*percent_) / 100.f);
}

// `by` is how far the bar reaches past its end: to the right if positive, else to the left. `push` adds speed that way.
void Slider::stretch(float by, const Spring& spring, float push) {
	const float length{abs(by)};
	const float speed{abs(push)};
	const auto  move = [&](Prop p, float to, float velocity) {
		if(velocity == 0.f && ctx_->get_prop(track_, p) == to && !ctx_->is_animating(track_, p))
			return;
		ctx_->animate(Object::SAnimDesc{
			.h_ = track_, .to_ = to, .s_ = spring, .delay_ = 0.f, .p_ = p, .on_done_ = {}, .velocity_ = velocity});
	};
	move(Prop::X, min(by, 0.f), min(push, 0.f));
	move(Prop::W, desc_.width_ + length, speed);
	move(Prop::Y, length * k_thinning * .5f, speed * k_thinning * .5f);
	move(Prop::H, desc_.height_ - length * k_thinning, -speed * k_thinning);
}

void Slider::pull_to(float x, bool should_follow) {
	const float low{desc_.min_ * desc_.width_};
	const float end{clamp(x, low, desc_.width_)};
	const float past{x - end};
	// After a press far away the fill is still on its way; let it arrive instead of jumping the rest.
	const bool is_late{ctx_->is_animating(fill_, Prop::W) &&
		abs(min(ctx_->get_frame(fill_).width_, desc_.width_) - end) > k_caught_up};
	change(end / desc_.width_, !should_follow || is_late);
	stretch(copysign(resist(abs(past)), past), Springs::k_press, 0.f);
}

void Slider::on_pointer(const Object::Event& e) {
	const float x{e.x_ - ctx_->get_absolute_frame(box_).x_};
	switch(e.type_) {
		case EventType::Press: {
			if(e.button_ != Object::Button::Left || !is_enabled_)
				return;
			is_held_ = true;
			grab_    = x - level_ * desc_.width_;
			if(abs(grab_) <= k_grab_reach)
				return;
			grab_ = 0.f;
			pull_to(x, false);
			return;
		}
		case EventType::DragStart:
		case EventType::Drag:
			if(is_held_)
				pull_to(x - grab_, true);
			return;
		case EventType::Release:
		case EventType::DragEnd:
		case EventType::HoverLeave: // all a cancelled press leaves behind
			if(!exchange(is_held_, false))
				return;
			stretch(0.f, Springs::k_rubber, 0.f);
			if(desc_.on_release_)
				desc_.on_release_();
			return;
		default:
			return;
	}
}

void Slider::on_scroll(const Object::Event& e) {
	if(is_held_ || !is_enabled_)
		return;
	const float wanted{level_ - e.dy_ / k_scroll_range};
	const float level{clamp(wanted, desc_.min_, 1.f)};
	change(level, true);
	if(wanted == level)
		return;
	const float past{(wanted - level) * k_scroll_range};
	const float stretched{ctx_->get_frame(track_).width_ - desc_.width_};
	const float room{clamp(1.f - stretched / k_max_stretch, 0.f, 1.f)};
	const float speed{max(ctx_->get_velocity(track_, Prop::W), 0.f)}; // of the pushes before
	const float push{clamp(abs(past) * k_scroll_push * room, 0.f, max(k_max_push - speed, 0.f))};
	stretch(0.f, Springs::k_rubber, copysign(push, past));
}
