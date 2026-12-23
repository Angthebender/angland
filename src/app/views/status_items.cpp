#include "app/views/status_items.hpp"

#include <chrono>
#include <cmath>
#include <string_view>
#include <utility>
#include <vector>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/views/widgets.hpp"
#include "backend/timer.hpp"
#include "graphics/text.hpp"
#include "scene/animation.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_dot{8.f};
constexpr float k_dot_gap{4.f};
constexpr float k_end{11.f}; // from the last sign to the end of the pill
constexpr float k_clock_gap{8.f};
constexpr float k_clock_height{20.f};
constexpr float k_ring{16.f};
constexpr float k_ring_line{2.5f};
constexpr float k_ring_gap{5.f};
constexpr float k_digit{8.6f}; // widest digit of the 13 px font, so the pill does not breathe with the seconds
constexpr float k_colon{4.f};

constexpr Color k_green{.188f, .82f, .345f, 1.f};
constexpr Color k_orange{1.f, .624f, .039f, 1.f};
constexpr Color k_red{1.f, .271f, .227f, 1.f};
constexpr Color k_orange_track{1.f, .624f, .039f, .3f};
constexpr float k_paused_opacity{.55f};
constexpr float k_dot_start{.4f}; // scale a dot grows from
constexpr auto  k_leave{std::chrono::milliseconds{180}};

constexpr Timing k_fade{.duration_ = 180.f};

Object::Context* context{};
FontHandle       font{};
void (*on_resize)(){};
void (*on_clock_clicked)(){};

optional<StatusItems::Clock> clock_now{};
StatusItems::Privacy         privacy{};
float                        clock_share{1.f};
Timer::EventHandle           leave_timer{};

struct Nodes {
	Handle group_{};
	Handle ring_{}, text_{};
	Handle text_box_{};
	Handle mic_{}, camera_{};
};

Nodes n{};

float get_text_width(const string_view text) {
	float width{};
	for(const char c : text)
		width += c >= '0' && c <= '9' ? k_digit : k_colon;
	return ceil(width);
}

bool has_camera() {
	return privacy.is_camera_on_;
}

bool has_mic() {
	return privacy.is_mic_on_ || privacy.is_mic_muted_;
}

float get_clock_width() {
	return k_ring + k_ring_gap + get_text_width(clock_now->text_);
}

Handle make_fixed(const Handle h) {
	context->set_size_mode(h, Object::Axis::Horizontal, Object::SizeMode::Fixed);
	context->set_size_mode(h, Object::Axis::Vertical, Object::SizeMode::Fixed);
	return h;
}

float get_items_width() {
	float width{};
	if(clock_now)
		width += get_clock_width();
	if(clock_now && (has_mic() || has_camera()))
		width += k_clock_gap - k_dot_gap;
	for(const bool has_dot : {has_mic(), has_camera()})
		if(has_dot)
			width += k_dot + (width > 0.f ? k_dot_gap : 0.f);
	return width;
}

// Dots fit into the margin beside the time. They take room only on pages that fill the pill, or after a running timer.
float get_room() {
	const float width{StatusItems::get_width()};
	return clock_now ? width : width * (1.f - clock_share);
}

Handle make_dot(const Color& color, const bool is_new) {
	const Handle dot{make_fixed(context->create_rect(n.group_,
		Object::RectDesc{
			.frame_  = {.width_ = k_dot, .height_ = k_dot},
			.color_  = color,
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

void make_clock() {
	const Handle box{make_fixed(context->create_group(n.group_, {.width_ = get_clock_width(), .height_ = k_clock_height}))};
	context->set_layout(box, Widgets::row(k_ring_gap));
	n.ring_ = make_fixed(context->create_ring(box,
		Object::RingDesc{
			.frame_     = {.width_ = k_ring, .height_ = k_ring},
			.color_     = k_orange,
			.track_     = k_orange_track,
			.progress_  = clock_now->progress_,
			.thickness_ = k_ring_line,
		}));
	n.text_box_ = make_fixed(
		context->create_group(box, {.width_ = get_text_width(clock_now->text_), .height_ = k_clock_height}));
	context->set_layout(n.text_box_, Widgets::row(0.f));
	n.text_ = Widgets::make_text(*context, n.text_box_, font, k_orange);
	context->text(n.text_).set_text(clock_now->text_);
	context->set_opacity(box, clock_now->is_paused_ ? k_paused_opacity : 1.f);
	context->on_click(box, [](const Object::Event& e) {
		if(e.button_ == Object::Button::Left)
			on_clock_clicked();
	});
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
	// Timer first, so the dots keep their place at the end.
	if(clock_now) {
		make_clock();
		if(has_mic() || has_camera())
			make_fixed(context->create_group(n.group_, {.width_ = k_clock_gap - k_dot_gap * 2.f, .height_ = k_dot}));
	}
	if(has_mic())
		n.mic_ = make_dot(privacy.is_mic_muted_ ? k_red : k_orange, should_animate && !had_mic);
	if(has_camera())
		n.camera_ = make_dot(k_green, should_animate && !had_camera);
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

void init(Object::Context& ctx, FontHandle arg_font, void (*arg_on_resize)(), void (*arg_on_clock_clicked)()) {
	context          = &ctx;
	font             = arg_font;
	on_resize        = arg_on_resize;
	on_clock_clicked = arg_on_clock_clicked;
}

void set_clock(optional<Clock> clock) {
	if(clock == clock_now)
		return;
	// A tick only changes the digits and the ring.
	const bool is_tick{clock && clock_now && clock->is_paused_ == clock_now->is_paused_ &&
		get_text_width(clock->text_) == get_text_width(clock_now->text_)};
	clock_now = std::move(clock);
	if(!is_tick) {
		rebuild();
	} else if(n.text_) {
		context->text(n.text_).set_text(clock_now->text_);
		context->ring(n.ring_).set_progress(clock_now->progress_);
		Island::request_redraw(true);
	}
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

bool has_clock() {
	return clock_now.has_value();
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
