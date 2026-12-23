#include "app/drop.hpp"

#include <algorithm>
#include <utility>

#include "app/island.hpp"
#include "scene/animation.hpp"

using namespace std;
using Object::EventType;
using Object::Handle;
using Place = DropMotion::Place;

namespace {

constexpr float k_hover_scale{1.03f};
constexpr float k_clear_gap{4.f}; // the content of a melting ball is gone from here on
constexpr float k_roomy{.88f}; // share of its size from which a panel shows its content

Object::Context* context{};
Handle           root{};
Handle           pill{};
Handle           node{}; // clips the content and takes the pointer; the pill's node draws the shape of both
Handle           panel{};
Handle           ball{};
DropMotion       motion{};
Liquid::Pair     bodies{};
bool             is_panel_shown{};
bool             is_ball_shown{};

Liquid::Shape get_pill() {
	const Frame f{context->get_absolute_frame(pill)};
	return {.x_  = f.x_,
		.y_      = f.y_,
		.width_  = f.width_,
		.height_ = f.height_,
		.radius_ = context->rect(pill).get_radius() * context->get_absolute_scale(pill)};
}

void show(const Handle content, bool& is_shown, const bool should_show) {
	if(exchange(is_shown, should_show) == should_show)
		return;
	context->animate(Object::TAnimDesc{.h_ = content,
		.to_ = should_show ? 1.f : 0.f,
		.t_  = should_show ? Timings::k_content_in : Timings::k_content_out,
		.p_  = Prop::Opacity});
}

void on_hover(const Object::Event& e) {
	const bool is_over{e.type_ == EventType::HoverEnter && motion.get_place() == Place::Side};
	context->animate(
		Object::SAnimDesc{.h_ = node, .to_ = is_over ? k_hover_scale : 1.f, .s_ = Springs::k_press, .p_ = Prop::Scale});
}

void go(const Place place, const float width = 0.f, const float height = 0.f, const float radius = 0.f) {
	motion.go(place, get_pill(), width, height, radius);
	// The content keeps the size it will have: the drop uncovers it.
	if(place == Place::Below)
		context->set_size(panel, width, height);
	if(place != Place::Side && context->get_anim_target(node, Prop::Scale).value_or(context->get_scale(node)) != 1.f)
		context->animate(Object::SAnimDesc{.h_ = node, .to_ = 1.f, .s_ = Springs::k_press, .p_ = Prop::Scale});
	Island::request_redraw(true);
}

}

namespace Drop {

void init(Object::Context& ctx, const Handle arg_root, const Handle arg_pill, void (*on_click)(const Object::Event&)) {
	context  = &ctx;
	root     = arg_root;
	pill     = arg_pill;

	constexpr float k_ball{DropMotion::k_ball};
	node  = ctx.create_rect(root, Object::RectDesc{.frame_ = {.width_ = k_ball, .height_ = k_ball}});
	panel = ctx.create_group(node, {.width_ = k_ball, .height_ = k_ball});
	ball  = ctx.create_group(node, {.width_ = k_ball, .height_ = k_ball});
	ctx.rect(node).set_bare(true);
	ctx.set_floating(node, true);
	ctx.set_clip(node, true);
	ctx.set_scale_inherited(node, false);
	ctx.set_opacity(panel, 0.f);
	ctx.set_opacity(ball, 0.f);
	ctx.set_visible(node, false);
	ctx.on_click(node, on_click);
	ctx.on(node, EventType::HoverEnter | EventType::HoverLeave, on_hover);
}

void shutdown() {
	if(!context)
		return;
	context->rect(pill).set_pair(nullptr);
	context->destroy(node);
	context = nullptr;
}

void open(const float width, const float height, const float radius) {
	go(Place::Below, width, height, radius);
}

void rest() {
	go(Place::Side);
}

void absorb() {
	go(Place::Inside);
}

void reset() {
	motion.reset();
	is_panel_shown = is_ball_shown = false;
	for(const Handle h : {panel, ball}) {
		context->cancel_animation(h, Prop::Opacity);
		context->set_opacity(h, 0.f);
	}
	Island::request_redraw(true);
}

DropMotion::Place get_place() {
	return motion.get_place();
}

bool is_moving() {
	return motion.is_moving();
}

bool is_out() {
	return motion.is_out();
}

Handle get_panel() {
	return panel;
}

Handle get_ball() {
	return ball;
}

void follow(const float dt_ms) {
	const Liquid::Shape body{get_pill()};
	motion.step(dt_ms * .001f, body);
	bodies = motion.get_pair(body);
	context->rect(pill).set_pair(motion.is_out() || motion.is_moving() ? &bodies : nullptr);
	context->set_visible(node, motion.is_out());
	if(motion.is_moving())
		Island::request_redraw(true);
	if(!motion.is_out())
		return;

	const Frame   base{context->get_absolute_frame(root)};
	const Liquid::Shape shape{bodies.second_};
	const float   scale{context->get_scale(node)};
	context->set_pos(node, shape.x_ - base.x_, shape.y_ - base.y_);
	context->set_size(node, shape.width_, shape.height_);
	context->rect(node).set_radius(Liquid::get_radius(shape));
	context->set_pos(panel, (shape.width_ - context->get_frame(panel).width_) * .5f, 0.f);
	context->set_pos(ball, (shape.width_ - DropMotion::k_ball) * .5f, (shape.height_ - DropMotion::k_ball) * .5f);
	context->layout();
	if(scale != 1.f) {
		const Frame f{context->get_absolute_frame(node)};
		bodies.second_ = {.x_ = f.x_, .y_ = f.y_, .width_ = f.width_, .height_ = f.height_, .radius_ = shape.radius_ * scale};
	}

	show(panel, is_panel_shown, motion.get_growth() > k_roomy);
	if(motion.get_place() == Place::Inside && is_ball_shown) {
		// Gone by the time the ball touches the pill, so nothing is ever written across the neck.
		const float gap{Liquid::get_gap(bodies.first_, bodies.second_) - k_clear_gap};
		const float opacity{clamp(gap / (DropMotion::k_side_gap - k_clear_gap), 0.f, 1.f)};
		context->cancel_animation(ball, Prop::Opacity);
		context->set_opacity(ball, min(context->get_prop(ball, Prop::Opacity).value_or(0.f), opacity));
		is_ball_shown = opacity > 0.f;
	} else {
		show(ball, is_ball_shown, motion.is_ball_ready());
	}
}

const Liquid::Pair& get_pair() {
	return bodies;
}

Frame get_target(const Frame& arg_pill) {
	if(motion.get_place() == Place::Inside)
		return {.width_ = 0.f, .height_ = 0.f};
	const Liquid::Shape s{motion.get_target({.x_ = arg_pill.x_, .y_ = arg_pill.y_, .width_ = arg_pill.width_, .height_ = arg_pill.height_})};
	return {.x_ = s.x_, .y_ = s.y_, .width_ = s.width_, .height_ = s.height_};
}

}
