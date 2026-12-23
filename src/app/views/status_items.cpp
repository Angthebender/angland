#include "app/views/status_items.hpp"

#include <array>
#include <cmath>
#include <format>
#include <string_view>
#include <utility>
#include <vector>

#include "app/clock_tools.hpp"
#include "app/island.hpp"
#include "app/views/digits.hpp"
#include "app/views/palette.hpp"
#include "app/views/panel.hpp"
#include "app/views/timer_view.hpp"
#include "app/views/widgets.hpp"
#include "graphics/image.hpp"
#include "graphics/renderer.hpp"
#include "scene/animation.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_gap{6.f};
constexpr float k_end{9.f};       // from a badge to the end of the pill: as much as above and below it
constexpr float k_clock_end{14.f}; // from the digits to the end
constexpr float k_badge{20.f};
constexpr float k_glyph{14.f};
constexpr float k_ring{16.f};
constexpr float k_ring_line{2.5f};
constexpr float k_ring_gap{5.f};
constexpr float k_paused_opacity{.55f};

Object::Context* context{};
FontHandle       font{};
void (*on_resize)(){};
void (*on_clock_clicked)(){};

optional<StatusItems::Clock> clock_now{};
StatusItems::Privacy         privacy{};

struct Nodes {
	Handle group_{};
	Handle clock_{}, ring_{};
};

Nodes n{};

Digits          clock_text{};
Digits::Metrics clock_metrics{};

float get_text_width(const string_view text) {
	return Digits::get_width(text, clock_metrics);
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

Handle make_image(const Handle parent, const string_view glyph, const float size) {
	const Handle image{make_fixed(
		context->create_image(parent, Object::ImageDesc{.frame_ = {.width_ = size, .height_ = size}}))};
	const float scale{Renderer::get_text_scale()};
	const auto  path{format("{}/glyph-icons/{}.png", ANGLAND_RESOURCE_DIR, glyph)};
	if(const auto px{Image::load_strip(path.c_str(), 1, static_cast<int>(lround(size * scale)))})
		context->image(image).set_pixels(px->width_, px->height_, px->format_, px->data_, scale);
	return image;
}

void make_badge(const string_view glyph, const Color& color) {
	const Handle badge{make_fixed(context->create_rect(n.group_,
		Object::RectDesc{
			.frame_  = {.width_ = k_badge, .height_ = k_badge},
			.color_  = color,
			.radius_ = k_badge * .5f,
		}))};
	Object::LayoutData centered{};
	centered.align_   = Object::Alignment::Center;
	centered.justify_ = Object::Justify::Center;
	context->set_layout(badge, centered);
	make_image(badge, glyph, k_glyph);
}

void make_clock() {
	n.clock_ = make_fixed(context->create_group(n.group_, {.width_ = get_clock_width(), .height_ = k_badge}));
	context->set_layout(n.clock_, Widgets::row(k_ring_gap));
	if(clock_now->is_stopwatch_)
		context->image(make_image(n.clock_, "stopwatch", k_ring)).set_tint(Palette::k_orange);
	else
		n.ring_ = make_fixed(context->create_ring(n.clock_,
			Object::RingDesc{
				.frame_     = {.width_ = k_ring, .height_ = k_ring},
				.color_     = Palette::k_orange,
				.track_     = Palette::k_orange_soft,
				.progress_  = clock_now->progress_,
				.thickness_ = k_ring_line,
			}));
	clock_text.start(*context, n.clock_, font, clock_metrics, Palette::k_orange);
	clock_text.set_text(clock_now->text_);
	context->set_opacity(n.clock_, clock_now->is_paused_ ? k_paused_opacity : 1.f);
	context->on_click(n.clock_, [](const Object::Event& e) {
		if(e.button_ != Object::Button::Left)
			return;
		TimerView::select(clock_now && clock_now->is_stopwatch_ ? TimerView::Tab::Stopwatch : TimerView::Tab::Timer);
		on_clock_clicked();
	});
}

void build() {
	vector<Handle> old{};
	for(const Handle h : context->children(n.group_))
		old.push_back(h);
	for(const Handle h : old)
		context->destroy(h);
	n = {.group_ = n.group_};
	clock_text.stop();
	context->set_size(n.group_, StatusItems::get_width(), Widgets::k_page_height);
	// Timer first, so the badges keep their place at the end.
	if(clock_now)
		make_clock();
	if(has_mic())
		make_badge(privacy.is_mic_muted_ ? "mic_off" : "mic_on", privacy.is_mic_muted_ ? Panel::k_red : Palette::k_orange);
	if(has_camera())
		make_badge("camera", Panel::k_green);
}

void rebuild() {
	if(!n.group_)
		return;
	build();
	on_resize();
	Island::request_redraw(true);
}

}

namespace StatusItems {

void init(Object::Context& ctx, FontHandle arg_font, void (*arg_on_resize)(), void (*arg_on_clock_clicked)()) {
	context          = &ctx;
	font             = arg_font;
	clock_metrics    = Digits::measure(font);
	on_resize        = arg_on_resize;
	on_clock_clicked = arg_on_clock_clicked;
}

void set_clock(optional<Clock> clock) {
	if(clock == clock_now)
		return;
	// A tick only changes the digits and the ring.
	const bool is_tick{clock && clock_now && clock->is_paused_ == clock_now->is_paused_ &&
		clock->is_stopwatch_ == clock_now->is_stopwatch_ &&
		get_text_width(clock->text_) == get_text_width(clock_now->text_)};
	clock_now = std::move(clock);
	if(!is_tick) {
		rebuild();
	} else if(n.clock_) {
		clock_text.set_text(clock_now->text_);
		if(n.ring_)
			context->ring(n.ring_).set_progress(clock_now->progress_);
		Island::request_redraw(true);
	}
}

void set_privacy(const Privacy& arg_privacy) {
	if(exchange(privacy, arg_privacy) != arg_privacy)
		rebuild();
}

float get_width() {
	float width{};
	if(clock_now)
		width += k_gap + get_clock_width();
	if(has_mic())
		width += k_gap + k_badge;
	if(has_camera())
		width += k_gap + k_badge;
	return width > 0.f ? width + (has_mic() || has_camera() ? k_end : k_clock_end) - k_gap : 0.f;
}

void start(const Handle row) {
	// Nobody kept the time up to date while the pill was not there.
	ClockTools::set_watching(ClockTools::Viewer::Pill, true);
	n.group_ = make_fixed(context->create_group(row, {.width_ = get_width(), .height_ = Widgets::k_page_height}));
	Object::LayoutData layout{Widgets::row(k_gap)};
	layout.justify_ = Object::Justify::Start;
	context->set_layout(n.group_, layout);
	build();
}

void stop() {
	ClockTools::set_watching(ClockTools::Viewer::Pill, false);
	clock_text.stop();
	if(n.group_)
		context->destroy(n.group_);
	n = {};
}

}
