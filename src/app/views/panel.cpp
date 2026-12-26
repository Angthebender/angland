#include "app/views/panel.hpp"

#include <array>
#include <cmath>
#include <format>

#include "app/views/widgets.hpp"
#include "graphics/image.hpp"
#include "graphics/renderer.hpp"
#include "scene/animation.hpp"

using namespace std;
using Object::EventType;
using Object::Handle;

namespace {

constexpr float k_back_icon{14.f};
constexpr float k_track_width{44.f};
constexpr float k_track_height{26.f};
constexpr float k_knob_inset{2.f};
constexpr float k_knob{k_track_height - 2.f * k_knob_inset};
constexpr float k_knob_travel{k_track_width - k_track_height};

void color_to(Object::Context& ctx, Handle h, const Color& to, bool should_animate) {
	constexpr array k_channels{Prop::ColorR, Prop::ColorG, Prop::ColorB, Prop::ColorA};
	for(size_t i{}; i < k_channels.size(); ++i) {
		if(should_animate) {
			ctx.animate(Object::TAnimDesc{
				.h_ = h, .to_ = to[i], .t_ = Timings::k_quick, .delay_ = 0.f, .p_ = k_channels[i], .on_done_ = {}});
		} else {
			ctx.cancel_animation(h, k_channels[i]);
			ctx.set_prop(h, k_channels[i], to[i]);
		}
	}
}

void scale_to(Object::Context& ctx, Handle h, float to) {
	if(ctx.get_scale(h) == to && !ctx.is_animating(h, Prop::Scale))
		return;
	ctx.animate(Object::SAnimDesc{.h_ = h, .to_ = to, .s_ = Springs::k_press, .delay_ = 0.f, .p_ = Prop::Scale});
}

bool is_opaque(const Object::Context& ctx, Handle h) {
	const float alpha{ctx.get_anim_target(h, Prop::ColorA).value_or(ctx.get_prop(h, Prop::ColorA).value_or(0.f))};
	return alpha > Panel::k_fill_hover[3];
}

void give_feedback(Object::Context& ctx, const Object::Event& e, const Color& rest, const Color& hover) {
	switch(e.type_) {
		case EventType::HoverEnter:
			if(!is_opaque(ctx, e.target_)) // a button that is on keeps its color
				color_to(ctx, e.target_, hover, true);
			break;
		case EventType::HoverLeave: // also all that a cancelled press leaves behind
			if(!is_opaque(ctx, e.target_))
				color_to(ctx, e.target_, rest, true);
			scale_to(ctx, e.target_, 1.f);
			break;
		case EventType::Press:
			scale_to(ctx, e.target_, Panel::k_press_scale);
			break;
		case EventType::Release:
			scale_to(ctx, e.target_, 1.f);
			break;
		default:
			break;
	}
}

void on_filled(Object::Context& ctx, const Object::Event& e) {
	give_feedback(ctx, e, Panel::k_fill, Panel::k_fill_hover);
}

void on_plain(Object::Context& ctx, const Object::Event& e) {
	give_feedback(ctx, e, Panel::k_clear, Panel::k_fill);
}

}

namespace Panel {

Handle make_box(Object::Context& ctx, Handle parent, const Object::LayoutData& layout) {
	const Handle h{ctx.create_group(parent)};
	ctx.set_layout(h, layout);
	ctx.set_size_mode(h, Object::Axis::Horizontal, Object::SizeMode::Fit);
	ctx.set_size_mode(h, Object::Axis::Vertical, Object::SizeMode::Fit);
	return h;
}

bool upload(Object::Context& ctx, Handle image, string_view file, float size, int frames) {
	const float scale{Renderer::get_text_scale()};
	const int   side{max(1, static_cast<int>(lround(size * scale)))};
	const auto  path{format("{}/{}.png", ANGLAND_RESOURCE_DIR, file)};
	const auto  px{Image::load_strip(path.c_str(), frames, side)};
	if(!px)
		return false;
	ctx.image(image).set_pixels(px->width_, px->height_, px->format_, px->data_, scale);
	return true;
}

Handle make_image(Object::Context& ctx, Handle parent, float size) {
	const Handle h{ctx.create_image(parent, Object::ImageDesc{.frame_ = {.width_ = size, .height_ = size}})};
	ctx.set_size_mode(h, Object::Axis::Horizontal, Object::SizeMode::Fixed);
	ctx.set_size_mode(h, Object::Axis::Vertical, Object::SizeMode::Fixed);
	return h;
}

Handle make_icon(Object::Context& ctx, Handle parent, string_view file, float size, const Color& tint) {
	const Handle h{make_image(ctx, parent, size)};
	ctx.image(h).set_tint(tint);
	upload(ctx, h, format("glyph-icons/{}", file), size);
	return h;
}

Handle make_button(Object::Context& ctx,
	Handle                          parent,
	const Frame&                    frame,
	float                           radius,
	Style                           style,
	Object::EventCallback           on_click,
	uint32_t                        tag) {
	const bool   is_filled{style == Style::Filled};
	const Handle h{ctx.create_rect(parent,
		Object::RectDesc{.frame_ = frame, .color_ = is_filled ? k_fill : k_clear, .radius_ = radius})};
	ctx.set_layout(h, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	ctx.set_tag(h, tag);
	ctx.on_click(h, on_click);
	ctx.on(h,
		EventType::HoverEnter | EventType::HoverLeave | EventType::Press | EventType::Release,
		is_filled ? Object::EventCallback::bind<&on_filled>(ctx) : Object::EventCallback::bind<&on_plain>(ctx));
	return h;
}

void show_plain(Object::Context& ctx, const Object::Event& e) {
	on_plain(ctx, e);
}

Handle make_round_button(Object::Context& ctx,
	Handle                                parent,
	string_view                           icon,
	float                                 icon_size,
	Object::EventCallback                 on_click) {
	const Handle h{make_button(ctx,
		parent,
		{.width_ = k_button, .height_ = k_button},
		k_button / 2.f,
		Style::Filled,
		on_click)};
	make_icon(ctx, h, icon, icon_size, Panel::k_primary);
	return h;
}

void set_on(Object::Context& ctx, Handle button, bool is_on, bool should_animate) {
	color_to(ctx, button, is_on ? k_accent : ctx.get_hovered() == button ? k_fill_hover : k_fill, should_animate);
}

void set_color(Object::Context& ctx, Handle button, const Color& color, bool should_animate) {
	color_to(ctx, button, color, should_animate);
}

Handle make_back(Object::Context& ctx, Handle parent, Object::EventCallback on_click) {
	const Handle h{make_round_button(ctx, parent, "chevron", k_back_icon, on_click)};
	for(const Handle icon : ctx.children(h))
		ctx.image(icon).set_uv({.u0_ = 1.f, .v0_ = 0.f, .u1_ = 0.f, .v1_ = 1.f});
	return h;
}

Handle make_switch(Object::Context& ctx, Handle parent, Object::EventCallback on_click) {
	const Handle track{ctx.create_rect(parent,
		Object::RectDesc{
			.frame_  = {.width_ = k_track_width, .height_ = k_track_height},
			.color_  = k_fill_hover,
			.radius_ = k_track_height / 2.f,
		})};
	ctx.on_click(track, on_click);
	ctx.create_rect(track,
		Object::RectDesc{
			.frame_  = {.x_ = k_knob_inset, .y_ = k_knob_inset, .width_ = k_knob, .height_ = k_knob},
			.color_  = Color::k_white,
			.radius_ = k_knob / 2.f,
		});
	return track;
}

void set_switch(Object::Context& ctx, Handle track, bool is_on, bool should_animate) {
	color_to(ctx, track, is_on ? k_accent : k_fill_hover, should_animate);
	const float x{k_knob_inset + (is_on ? k_knob_travel : 0.f)};
	for(const Handle knob : ctx.children(track)) {
		if(should_animate) {
			ctx.animate(Object::SAnimDesc{
				.h_ = knob, .to_ = x, .s_ = Springs::k_press, .delay_ = 0.f, .p_ = Prop::X});
		} else {
			ctx.cancel_animation(knob, Prop::X);
			ctx.set_prop(knob, Prop::X, x);
		}
	}
}

Handle make_action(Object::Context& ctx, Handle parent, float width, FontHandle font, const Color& color, string_view label, Object::EventCallback on_click) {
	const Handle button{make_button(ctx, parent, {.width_ = width, .height_ = k_action}, k_action / 2.f, Style::Filled, on_click)};
	const Handle text{Widgets::make_text(ctx, button, font, color)};
	ctx.text(text).set_text(label);
	return text;
}

Note make_note(Object::Context& ctx, Handle parent, FontHandle title_font, FontHandle text_font) {
	const Handle box{ctx.create_group(parent)};
	ctx.set_layout(box,
		{.padding_ = {.bottom_ = k_button}, // the middle of the page, not of what is under the header
		 .spacing_ = 4.f,
		 .dir_     = Object::Direction::Column,
		 .align_   = Object::Alignment::Center,
		 .justify_ = Object::Justify::Center});
	ctx.set_size_mode(box, Object::Axis::Horizontal, Object::SizeMode::Grow);
	ctx.set_size_mode(box, Object::Axis::Vertical, Object::SizeMode::Grow);
	ctx.set_visible(box, false);
	return {.box_ = box, .title_ = Widgets::make_text(ctx, box, title_font, k_primary), .text_ = Widgets::make_text(ctx, box, text_font, k_secondary)};
}

void set_note(Object::Context& ctx, const Note& note, string_view title, string_view text) {
	ctx.set_visible(note.box_, !title.empty());
	ctx.text(note.title_).set_text(title);
	ctx.text(note.text_).set_text(text);
	ctx.set_visible(note.text_, !text.empty());
}

}
