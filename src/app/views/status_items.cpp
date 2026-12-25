#include "app/views/status_items.hpp"

#include <chrono>
#include <cmath>
#include <utility>
#include <vector>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/views/palette.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"
#include "backend/timer.hpp"
#include "scene/animation.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_dot{6.f};
constexpr float k_dot_gap{4.f};
constexpr float k_dot_alpha{.85f}; // they glow for hours, so not at full strength
constexpr float k_end{12.f}; // from the last sign to the end of the pill; even with the dots, or the island sits on half pixels
constexpr float k_dot_start{.4f}; // scale a dot grows from
constexpr auto  k_leave{std::chrono::milliseconds{180}};

constexpr Timing k_fade{.duration_ = 180.f};

Object::Context* context{};
void (*on_resize)(){};

StatusItems::Privacy         privacy{};
float                        clock_share{1.f};
Timer::EventHandle           leave_timer{};

struct Nodes {
	Handle group_{};
	Handle mic_{}, camera_{};
};

Nodes n{};

bool has_camera() {
	return privacy.is_camera_on_;
}

bool has_mic() {
	return privacy.is_mic_on_ || privacy.is_mic_muted_;
}

Handle make_fixed(const Handle h) {
	context->set_size_mode(h, Object::Axis::Horizontal, Object::SizeMode::Fixed);
	context->set_size_mode(h, Object::Axis::Vertical, Object::SizeMode::Fixed);
	return h;
}

float get_items_width() {
	float width{};
	for(const bool has_dot : {has_mic(), has_camera()})
		if(has_dot)
			width += k_dot + (width > 0.f ? k_dot_gap : 0.f);
	return width;
}

// Dots fit into the margin beside the time. They take room only on pages that fill the pill.
float get_room() {
	const float width{StatusItems::get_width()};
	return width * (1.f - clock_share);
}

Handle make_dot(const Color& color, const bool is_new) {
	auto rgba{color.get_rgba()};
	rgba[3] = k_dot_alpha;
	const Handle dot{make_fixed(context->create_rect(n.group_,
		Object::RectDesc{
			.frame_  = {.width_ = k_dot, .height_ = k_dot},
			.color_  = rgba,
			.radius_ = k_dot * .5f,
		}))};
	if(is_new) {
		context->set_opacity(dot, 0.f);
		context->set_scale(dot, k_dot_start);
		for(const Prop prop : {Prop::Opacity, Prop::Scale})
			context->animate(Object::TAnimDesc{.h_ = dot, .to_ = 1.f, .t_ = k_fade, .delay_ = 0.f, .p_ = prop});
	}
	return dot;
}

void build(const bool should_animate) {
	const bool had_mic{context->is_alive(n.mic_)};
	const bool had_camera{context->is_alive(n.camera_)};
	Timer::cancel(leave_timer);
	leave_timer = {};
	vector<Handle> old{};
	for(const Handle h : context->children(n.group_))
		old.push_back(h);
	for(const Handle h : old)
		context->destroy(h);
	n = {.group_ = n.group_};
	context->set_size(n.group_, get_room(), Widgets::k_page_height);
	if(has_mic())
		n.mic_ = make_dot(privacy.is_mic_muted_ ? Panel::k_red : Palette::k_orange, should_animate && !had_mic);
	if(has_camera())
		n.camera_ = make_dot(Panel::k_green, should_animate && !had_camera);
	// A node instead of padding: a row without width has no room for padding.
	make_fixed(context->create_group(n.group_, {.width_ = k_end - k_dot_gap, .height_ = k_dot}));
}

void rebuild() {
	if(!n.group_)
		return;
	build(true);
	on_resize();
	Island::request_redraw(true);
}

}

namespace StatusItems {

void init(Object::Context& ctx, void (*arg_on_resize)()) {
	context   = &ctx;
	on_resize = arg_on_resize;
}

void set_privacy(const Privacy& arg_privacy) {
	if(exchange(privacy, arg_privacy) == arg_privacy)
		return;
	bool is_leaving{};
	for(const auto& [dot, is_wanted] : {pair{n.mic_, has_mic()}, pair{n.camera_, has_camera()}})
		if(!is_wanted && dot) {
			is_leaving = true;
			for(const Prop prop : {Prop::Opacity, Prop::Scale})
				context->animate(Object::TAnimDesc{
					.h_ = dot, .to_ = prop == Prop::Scale ? k_dot_start : 0.f, .t_ = k_fade, .delay_ = 0.f, .p_ = prop});
		}
	if(!is_leaving) {
		rebuild();
		return;
	}
	// The others move up once the dot is gone.
	Timer::cancel(leave_timer);
	leave_timer = Api::push_event(k_leave, [] { leave_timer = {}; rebuild(); }, 0.f);
	Island::request_redraw(true);
}

float get_width() {
	const float width{get_items_width()};
	return width > 0.f ? width + k_end : 0.f;
}

void set_clock_share(const float share, const Timing* const timing) {
	clock_share = share;
	if(!n.group_)
		return;
	if(timing)
		context->animate(
			Object::TAnimDesc{.h_ = n.group_, .to_ = get_room(), .t_ = *timing, .delay_ = 0.f, .p_ = Prop::W});
	else
		context->set_prop(n.group_, Prop::W, get_room());
}

void start(const Handle row, const float share) {
	clock_share = share;
	n.group_    = make_fixed(context->create_group(row, {.width_ = get_room(), .height_ = Widgets::k_page_height}));
	// Aligned to the end: dots without room of their own reach back over the page's margin.
	Object::LayoutData layout{Widgets::row(k_dot_gap)};
	layout.justify_ = Object::Justify::End;
	context->set_layout(n.group_, layout);
	build(false);
}

void stop() {
	Timer::cancel(leave_timer);
	leave_timer = {};
	if(n.group_)
		context->destroy(n.group_);
	n = {};
}

}
