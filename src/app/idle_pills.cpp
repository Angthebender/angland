#include "app/idle_pills.hpp"

#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/settings.hpp"
#include "app/views/palette.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"
#include "backend/timer.hpp"
#include "backend/wayland.hpp"
#include "scene/animation.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

constexpr float k_width{static_cast<float>(Island::k_rest_width)};
constexpr float k_height{static_cast<float>(Island::k_rest_height)};
constexpr float k_dots_end{12.f};
constexpr float k_clearance{6.f}; // from the screen edge once hidden

struct Pill {
	uint32_t        output_{};
	Object::Context scene_{16};
	Handle          root_{}, body_{}, time_{}, dots_{};
	bool            is_dirty_{true};
};

FontHandle               font{};
vector<unique_ptr<Pill>> pills{};
StatusItems::Privacy     privacy{};
bool                     is_out_of_sight{};
string                   shown{};
Timer::EventHandle       next_minute{};

float get_top() {
	return Settings::get_settings().anchor_top_;
}

float get_hidden_y() {
	return -(get_top() + k_height + k_clearance);
}

Pill* find(uint32_t output) {
	const auto it{ranges::find(pills, output, [](const auto& p) { return p->output_; })};
	return it == pills.end() ? nullptr : it->get();
}

void place_root(Pill& p) {
	p.scene_.set_layout(p.root_, {.padding_ = {.top_ = get_top()}, .justify_ = Object::Justify::Center});
}

void build_dots(Pill& p) {
	if(p.dots_)
		p.scene_.destroy(p.dots_);
	p.dots_ = p.scene_.create_group(p.body_, {.width_ = k_width, .height_ = k_height});
	float x{k_width - k_dots_end};
	const auto add = [&](const Color& color) {
		auto rgba{color.get_rgba()};
		rgba[3] = StatusItems::k_dot_alpha;
		x -= StatusItems::k_dot;
		p.scene_.create_rect(p.dots_,
			{.frame_  = {.x_ = x, .y_ = (k_height - StatusItems::k_dot) / 2.f, .width_ = StatusItems::k_dot, .height_ = StatusItems::k_dot},
			 .color_  = rgba,
			 .radius_ = StatusItems::k_dot / 2.f});
		x -= StatusItems::k_dot_gap;
	};
	if(privacy.is_camera_on_)
		add(Panel::k_green);
	if(privacy.is_mic_on_ || privacy.is_mic_muted_)
		add(privacy.is_mic_muted_ ? Panel::k_red : Palette::k_orange);
}

void show_time(Pill& p) {
	p.scene_.text(p.time_).set_text(shown);
	const auto width{p.scene_.text(p.time_).get_texture_width()};
	const auto height{p.scene_.text(p.time_).get_texture_height()};
	p.scene_.set_pos(p.time_, round((k_width - width) / 2.f), round((k_height - height) / 2.f));
}

void on_minute();

void plan_minute() {
	Api::cancel_event(next_minute);
	next_minute = {};
	if(pills.empty() || is_out_of_sight)
		return;
	const auto now{system_clock::now()};
	next_minute = Api::push_event(duration_cast<microseconds>(floor<minutes>(now) + minutes{1} - now), on_minute, 0.f);
}

void refresh_time() {
	string text{Widgets::format_time()};
	if(text == shown)
		return;
	shown = std::move(text);
	for(const auto& p : pills) {
		show_time(*p);
		p->is_dirty_ = true;
	}
	Island::request_redraw(true);
}

void on_minute() {
	next_minute = {};
	refresh_time();
	plan_minute();
}

Pill& add(uint32_t output) {
	auto  owned{make_unique<Pill>()};
	Pill& p{*owned};
	p.output_ = output;
	const auto [width, height]{Wayland::get_surface_size()};
	p.root_ = p.scene_.create_root(static_cast<float>(width), static_cast<float>(height));
	p.body_ = p.scene_.create_rect(p.root_,
		{.frame_  = {.width_ = k_width, .height_ = k_height},
		 .color_  = Settings::get_tint(),
		 .radius_ = Island::k_rest_radius,
		 .light_  = Island::k_edge_light});
	for(const Object::Axis axis : {Object::Axis::Horizontal, Object::Axis::Vertical})
		p.scene_.set_size_mode(p.body_, axis, Object::SizeMode::Fixed);
	p.scene_.set_clip(p.body_, true);
	place_root(p);
	p.time_ = Widgets::make_text(p.scene_, p.body_, font, Panel::k_primary);
	if(is_out_of_sight)
		p.scene_.set_prop(p.root_, Prop::Y, get_hidden_y());
	if(pills.empty())
		shown = Widgets::format_time();
	show_time(p);
	build_dots(p);
	pills.push_back(std::move(owned));
	if(!Timer::is_pending(next_minute))
		plan_minute();
	return p;
}

void follow_outputs() {
	const vector<uint32_t> outputs{Wayland::get_idle_outputs()};
	erase_if(pills, [&](const auto& p) { return !ranges::contains(outputs, p->output_); });
	for(const uint32_t output : outputs)
		if(!find(output))
			add(output);
	if(pills.empty())
		plan_minute();
}

Liquid::Shape shape_of(const Pill& p) {
	const Frame f{p.scene_.get_absolute_frame(p.body_)};
	return {.x_ = f.x_, .y_ = f.y_, .width_ = f.width_, .height_ = f.height_, .radius_ = p.scene_.get_prop(p.body_, Prop::Radius).value_or(0.f)};
}

}

namespace IdlePills {

void init(FontHandle arg_font) {
	font = arg_font;
}

void shutdown() {
	pills.clear();
	Api::cancel_event(next_minute);
	next_minute = {};
}

void leave_behind(uint32_t output, const Liquid::Shape& from) {
	erase_if(pills, [output](const auto& p) { return p->output_ == output; });
	Pill& p{add(output)};
	if(is_out_of_sight || (from.width_ == k_width && from.height_ == k_height))
		return;
	auto& scene{p.scene_};
	scene.set_size(p.body_, from.width_, from.height_);
	scene.rect(p.body_).set_radius(from.radius_);
	const auto& spring{from.width_ * from.height_ < k_width * k_height ? Springs::k_expand : Springs::k_collapse};
	for(const auto& [prop, to] : {pair{Prop::W, k_width}, pair{Prop::H, k_height}, pair{Prop::Radius, Island::k_rest_radius}})
		scene.animate(Object::SAnimDesc{.h_ = p.body_, .to_ = to, .s_ = spring, .delay_ = 0.f, .p_ = prop});
	// It stays at the middle of what is still wide.
	const float x{scene.get_frame(p.time_).x_};
	scene.set_prop(p.time_, Prop::X, x + (from.width_ - k_width) / 2.f);
	scene.animate(Object::SAnimDesc{.h_ = p.time_, .to_ = x, .s_ = spring, .delay_ = 0.f, .p_ = Prop::X});
	for(const Handle h : {p.time_, p.dots_}) {
		scene.set_opacity(h, 0.f);
		scene.animate(Object::TAnimDesc{
			.h_ = h, .to_ = 1.f, .t_ = Timings::k_content_in, .delay_ = Timings::k_content_in_delay, .p_ = Prop::Opacity});
	}
}

optional<Liquid::Shape> get_shape(uint32_t output) {
	const Pill* const p{find(output)};
	return p ? optional{shape_of(*p)} : nullopt;
}

void set_hidden(bool is_hidden) {
	if(exchange(is_out_of_sight, is_hidden) == is_hidden)
		return;
	if(!is_hidden)
		refresh_time();
	for(const auto& p : pills)
		p->scene_.animate(Object::SAnimDesc{.h_ = p->root_,
			.to_                                = is_hidden ? get_hidden_y() : 0.f,
			.s_                                 = is_hidden ? Springs::k_collapse : Springs::k_drop,
			.delay_                             = 0.f,
			.p_                                 = Prop::Y});
	plan_minute();
}

void set_privacy(const StatusItems::Privacy& arg_privacy) {
	if(exchange(privacy, arg_privacy) == arg_privacy)
		return;
	for(const auto& p : pills) {
		build_dots(*p);
		p->is_dirty_ = true;
	}
	Island::request_redraw(true);
}

void refresh() {
	shown.clear(); // the clock may have changed between 12 and 24 hours
	refresh_time();
	for(const auto& p : pills) {
		p->scene_.rect(p->body_).set_color(Settings::get_tint());
		place_root(*p);
		p->is_dirty_ = true;
	}
}

void update(float dt_ms) {
	follow_outputs();
	const auto [width, height]{Wayland::get_surface_size()};
	for(const auto& p : pills) {
		const bool was_moving{p->scene_.is_animating()};
		if(!was_moving && !p->is_dirty_)
			continue;
		p->is_dirty_ = false;
		p->scene_.set_size(p->root_, static_cast<float>(width), static_cast<float>(height));
		p->scene_.update(dt_ms);
		p->scene_.layout();
		const float middle{static_cast<float>(width) / 2.f};
		const Frame input{is_out_of_sight ? Island::get_reveal_area(static_cast<float>(width))
			: Frame{middle - k_width / 2.f, get_top(), k_width, k_height}};
		Wayland::set_idle_pill(p->output_, shape_of(*p), input, p->scene_.is_animating());
	}
}

bool is_animating() {
	return ranges::any_of(pills, [](const auto& p) { return p->scene_.is_animating(); });
}

Object::Context* get_scene(uint32_t output) {
	Pill* const p{find(output)};
	return p ? &p->scene_ : nullptr;
}

}
