#include "app/views/music_parts.hpp"

#include <optional>
#include <utility>

#include "app/views/music_player.hpp"
#include "app/views/panel.hpp"
#include "music/media.hpp"

using namespace std;
using Object::Handle;

namespace {

struct Nodes {
	Handle            root_{};
	MusicParts::Cover cover_{};
	Widgets::Bars     bars_{};
};

Object::Context* context{};
Nodes            n{};
const Spring*    spring{&Springs::k_expand}; // the one the island itself uses for this change
float            home_x{};
float            art_side{};
float            art_right{}; // where its right edge belongs
bool             is_listening{};
optional<Frame>  picked_up_at{};

void place(Handle h, Prop p, float to, bool should_animate) {
	if(should_animate) {
		context->animate(Object::SAnimDesc{.h_ = h, .to_ = to, .s_ = *spring, .delay_ = 0.f, .p_ = p});
		return;
	}
	context->cancel_animation(h, p);
	context->set_prop(h, p, to);
}

void fade(Handle h, float to, bool should_animate) {
	if(should_animate) {
		context->animate(Object::TAnimDesc{
			.h_ = h, .to_ = to, .t_ = Timings::k_content_in, .delay_ = 0.f, .p_ = Prop::Opacity});
		return;
	}
	context->cancel_animation(h, Prop::Opacity);
	context->set_opacity(h, to);
}

void place_all(const MusicParts::Layout& l, bool should_animate) {
	place(n.cover_.group_, Prop::X, l.art_.x_, should_animate);
	place(n.cover_.group_, Prop::Y, l.art_.y_, should_animate);
	for(const Handle h : {n.cover_.tile_, n.cover_.art_}) {
		place(h, Prop::W, l.art_.width_, should_animate);
		place(h, Prop::H, l.art_.height_, should_animate);
		place(h, Prop::Radius, l.art_radius_, should_animate);
	}
	place(n.cover_.note_, Prop::W, l.note_, should_animate);
	place(n.cover_.note_, Prop::H, l.note_, should_animate);
	place(n.bars_.group_, Prop::X, l.bars_x_, should_animate);
	place(n.bars_.group_, Prop::Y, l.bars_y_, should_animate);
	Widgets::shape_bars(*context, n.bars_, l.bars_, should_animate);
	fade(n.bars_.group_, l.has_bars_ ? 1.f : 0.f, should_animate);
	art_side  = l.art_.width_;
	art_right = l.art_.x_ + l.art_.width_;
}

void build() {
	n.root_  = context->create_group({}, {.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = 0.f});
	n.cover_ = MusicParts::make_cover(*context, n.root_);
	n.bars_  = Widgets::make_bars(*context, n.root_, Widgets::k_bars_compact, 0.f, 0.f);
}

}

namespace MusicParts {

Cover make_cover(Object::Context& ctx, Handle parent) {
	Cover c{};
	c.group_ = ctx.create_group(parent, {.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = 0.f});
	c.tile_  = ctx.create_rect(c.group_, {.frame_ = {0.f, 0.f, 0.f, 0.f}, .color_ = Panel::k_fill, .radius_ = 0.f});
	ctx.set_layout(c.tile_, Widgets::row(0.f));
	c.note_ = MusicPlayerView::make_note(ctx, c.tile_);
	c.art_  = ctx.create_image(c.group_, {.frame_ = {0.f, 0.f, 0.f, 0.f}, .texture_ = {}, .radius_ = 0.f});
	ctx.set_size_mode(c.art_, Object::Axis::Horizontal, Object::SizeMode::Fixed);
	ctx.set_size_mode(c.art_, Object::Axis::Vertical, Object::SizeMode::Fixed);
	return c;
}

Cover make_pill_cover(Object::Context& ctx, Handle parent) {
	const Cover cover{make_cover(ctx, parent)};
	ctx.set_pos(cover.group_, 0.f, k_pill.art_.y_);
	for(const Handle h : {cover.tile_, cover.art_}) {
		ctx.set_size(h, k_pill_art, k_pill_art);
		ctx.set_prop(h, Prop::Radius, k_pill.art_radius_);
	}
	ctx.set_size(cover.note_, k_pill.note_, k_pill.note_);
	refresh_cover(ctx, cover);
	return cover;
}

void refresh_cover(Object::Context& ctx, const Cover& cover) {
	Widgets::refresh_art(ctx, cover.art_);
	ctx.set_visible(cover.tile_, !Media::get_artwork());
}

bool pick_up() {
	if(!is_alive())
		return false;
	picked_up_at = context->get_absolute_frame(n.root_);
	context->detach(n.root_);
	return true;
}

void start(Object::Context& ctx, Handle parent, float center_x, const Layout& layout) {
	context = &ctx;
	home_x  = center_x;
	if(picked_up_at) {
		spring = layout.art_.width_ > art_side ? &Springs::k_expand : &Springs::k_collapse;
		context->attach(n.root_, parent);
		place_all(layout, true);
		show(true, true); // the player hides them when nothing plays
		return;
	}
	stop();
	build();
	context->attach(n.root_, parent);
	context->set_pos(n.root_, home_x, 0.f);
	place_all(layout, false);
	refresh_artwork();
}

void move(const Layout& layout) {
	spring = &Springs::k_expand;
	place_all(layout, true);
}

void land() {
	if(!picked_up_at)
		return;
	const Frame from{*exchange(picked_up_at, nullopt)};
	if(!context->parent(n.root_)) {
		stop(); // the new view did not take them
		return;
	}
	context->cancel_animation(n.root_, Prop::X);
	context->set_pos(n.root_, home_x, 0.f);
	context->layout();
	const Frame to{context->get_absolute_frame(n.root_)};
	context->set_pos(n.root_, home_x + from.x_ - to.x_, from.y_ - to.y_);
	place(n.root_, Prop::X, home_x, true);
	place(n.root_, Prop::Y, 0.f, true);
}

void stop() {
	if(picked_up_at)
		return;
	listen(false);
	if(is_alive())
		context->destroy(n.root_);
	n = {};
}

bool is_alive() {
	return context && context->is_alive(n.root_);
}

Handle get_root() {
	return n.root_;
}

float get_art_lag() {
	return context->get_frame(n.cover_.group_).x_ + context->get_frame(n.cover_.art_).width_ - art_right;
}

void refresh_artwork() {
	refresh_cover(*context, n.cover_);
}

void show(bool is_shown, bool should_animate) {
	fade(n.root_, is_shown ? 1.f : 0.f, should_animate);
}

void listen(bool should_listen) {
	Widgets::hold_spectrum(is_listening, should_listen);
}

bool update_bars(bool is_active) {
	return Widgets::set_bars(*context, n.bars_, is_active);
}

}
