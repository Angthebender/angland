#include "app/card.hpp"

#include <algorithm>
#include <utility>

#include "app/fullscreen.hpp"
#include "app/island.hpp"
#include "app/settings.hpp"
#include "backend/effects/compositor_effects.hpp"
#include "backend/wayland.hpp"
#include "scene/animation.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_clearance{8.f}; // past the screen edge once it is out

Object::Context scene{128};
Handle          root{}, body{};
bool            is_shown{};
bool            is_above{};
uint32_t        output{};
float           width{}, height{};

float get_margin() {
	return Settings::get_settings().anchor_top_;
}

float get_way_out() {
	return width + get_margin() + k_clearance;
}

void slide_to(float x, const Spring& spring) {
	scene.animate(Object::SAnimDesc{.h_ = root, .to_ = x, .s_ = spring, .delay_ = 0.f, .p_ = Prop::X});
}

Object::Button to_button(Wayland::PointerButton button) {
	switch(button) {
		case Wayland::PointerButton::Right: return Object::Button::Right;
		case Wayland::PointerButton::Middle: return Object::Button::Middle;
		default: return Object::Button::Left;
	}
}

void on_button(Wayland::PointerButton button, bool is_pressed) {
	if(button == Wayland::PointerButton::Other)
		return;
	scene.pointer_button(to_button(button), is_pressed);
	if(is_pressed && scene.is_pressed())
		Wayland::grab_input();
	Island::request_redraw(true);
}

// Where the user is, unless a film runs there and the message can wait.
uint32_t choose_output() {
	const uint32_t focused{Wayland::find_output(CompositorEffects::get_focused_monitor())};
	const uint32_t here{focused != 0 ? focused : Wayland::get_active_output()};
	if(is_above || !Fullscreen::covers(here))
		return here;
	const auto outputs{Wayland::get_outputs()};
	const auto free{ranges::find_if_not(outputs, Fullscreen::covers)};
	return free == outputs.end() ? here : *free;
}

void drop() {
	if(root)
		scene.destroy(exchange(root, {}));
	body = {};
	Wayland::close_card();
}

void build() {
	const auto [surface_width, surface_height]{Wayland::get_surface_size()};
	root = scene.create_root(static_cast<float>(surface_width), static_cast<float>(surface_height));
	body = scene.create_rect(root,
		{.frame_ = {.width_ = width, .height_ = height}, .color_ = Settings::get_tint(), .light_ = Island::k_edge_light});
	for(const Object::Axis axis : {Object::Axis::Horizontal, Object::Axis::Vertical})
		scene.set_size_mode(body, axis, Object::SizeMode::Fixed);
	scene.set_clip(body, true);
}

Liquid::Shape get_shape() {
	const Frame f{scene.get_absolute_frame(body)};
	return {.x_ = f.x_, .y_ = f.y_, .width_ = f.width_, .height_ = f.height_, .radius_ = scene.get_prop(body, Prop::Radius).value_or(0.f)};
}

}

namespace Card {

void init() {
	Wayland::set_card_callbacks({
		.motion_ = [](float x, float y, float middle) { scene.pointer_move(x, y, middle); },
		.button_ = on_button,
		.scroll_ = [](float dy) { scene.pointer_scroll(dy); },
		.leave_  = [] { scene.pointer_cancel(); },
		.enter_  = nullptr,
	});
}

void shutdown() {
	is_shown = false;
	drop();
}

Object::Context& get_scene() {
	return scene;
}

Handle open(float arg_width, float arg_height, float radius, bool arg_is_above) {
	width    = arg_width;
	height   = arg_height;
	if(!exchange(is_above, arg_is_above) && is_above && root && choose_output() != output)
		drop(); // it goes to where the user is, rather than after the one before it
	const bool is_new{!root};
	if(is_new) {
		output = choose_output();
		build();
		scene.rect(body).set_radius(radius);
		scene.set_prop(root, Prop::X, get_way_out());
	} else {
		for(const auto& [prop, to] : {pair{Prop::W, width}, pair{Prop::H, height}, pair{Prop::Radius, radius}})
			scene.animate(Object::SAnimDesc{.h_ = body, .to_ = to, .s_ = Springs::k_expand, .delay_ = 0.f, .p_ = prop});
	}
	is_shown = true;
	scene.set_layout(root,
		{.padding_ = {.top_ = get_margin(), .right_ = get_margin()}, .justify_ = Object::Justify::End});
	scene.rect(body).set_color(Settings::get_tint());
	slide_to(0.f, Springs::k_expand);
	Island::request_redraw(true);
	return body;
}

void close() {
	if(!exchange(is_shown, false))
		return;
	slide_to(get_way_out(), Springs::k_collapse);
	Island::request_redraw(true);
}

bool is_open() {
	return is_shown;
}

void pull(float dx) {
	scene.cancel_animation(root, Prop::X);
	scene.set_prop(root, Prop::X, max(dx, 0.f));
	Island::request_redraw(true);
}

void release() {
	slide_to(0.f, Springs::k_expand);
	Island::request_redraw(true);
}

bool dispatch_events() {
	return root && scene.dispatch_events();
}

void update(float dt_ms) {
	if(!root)
		return;
	Wayland::open_card(output, is_above); // again if its monitor went
	const auto [surface_width, surface_height]{Wayland::get_surface_size()};
	scene.set_size(root, static_cast<float>(surface_width), static_cast<float>(surface_height));
	scene.update(dt_ms);
	if(!is_shown && !scene.is_animating(root, Prop::X)) {
		drop();
		return;
	}
	scene.dispatch_events();
	scene.layout();
	const Liquid::Shape shape{get_shape()};
	Wayland::set_idle_pill(Wayland::k_card,
		shape,
		is_shown ? Frame{static_cast<float>(surface_width) - get_margin() - width, get_margin(), width, height} : Frame{.height_ = 0.f},
		scene.is_animating());
}

bool is_animating() {
	return root && scene.is_animating();
}

bool is_card(uint32_t output) {
	return output == Wayland::k_card;
}

}
