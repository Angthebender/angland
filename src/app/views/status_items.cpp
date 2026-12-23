#include "app/views/status_items.hpp"

#include <array>
#include <cmath>
#include <format>
#include <string_view>
#include <utility>
#include <vector>

#include "app/island.hpp"
#include "app/views/widgets.hpp"
#include "graphics/image.hpp"
#include "graphics/renderer.hpp"
#include "graphics/text.hpp"
#include "scene/animation.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_gap{6.f};
constexpr float k_end{10.f}; // from the last sign to the end of the pill
constexpr float k_badge{20.f};
constexpr float k_glyph{14.f};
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

Object::Context* context{};
FontHandle       font{};
void (*on_resize)(){};
void (*on_clock_clicked)(){};

optional<StatusItems::Clock> clock_now{};
StatusItems::Privacy         privacy{};

struct Nodes {
	Handle group_{};
	Handle ring_{}, text_{};
	Handle text_box_{};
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
	const Handle image{make_fixed(
		context->create_image(badge, Object::ImageDesc{.frame_ = {.width_ = k_glyph, .height_ = k_glyph}}))};
	const float scale{Renderer::get_text_scale()};
	const auto  path{format("{}/glyph-icons/{}.png", ANGLAND_RESOURCE_DIR, glyph)};
	if(const auto px{Image::load_strip(path.c_str(), 1, static_cast<int>(lround(k_glyph * scale)))})
		context->image(image).set_pixels(px->width_, px->height_, px->format_, px->data_, scale);
}

void make_clock() {
	const Handle box{make_fixed(context->create_group(n.group_, {.width_ = get_clock_width(), .height_ = k_badge}))};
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
		context->create_group(box, {.width_ = get_text_width(clock_now->text_), .height_ = k_badge}));
	context->set_layout(n.text_box_, Widgets::row(0.f));
	n.text_ = Widgets::make_text(*context, n.text_box_, font, k_orange);
	context->text(n.text_).set_text(clock_now->text_);
	context->set_opacity(box, clock_now->is_paused_ ? k_paused_opacity : 1.f);
	context->on_click(box, [](const Object::Event& e) {
		if(e.button_ == Object::Button::Left)
			on_clock_clicked();
	});
}

void build() {
	vector<Handle> old{};
	for(const Handle h : context->children(n.group_))
		old.push_back(h);
	for(const Handle h : old)
		context->destroy(h);
	n.ring_ = n.text_ = n.text_box_ = {};
	context->set_size(n.group_, StatusItems::get_width(), Widgets::k_page_height);
	// Timer first, so the badges keep their place at the end.
	if(clock_now)
		make_clock();
	if(has_mic())
		make_badge(privacy.is_mic_muted_ ? "mic_off" : "mic_on", privacy.is_mic_muted_ ? k_red : k_orange);
	if(has_camera())
		make_badge("camera", k_green);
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
	return width > 0.f ? width + k_end - k_gap : 0.f;
}

void start(const Handle row) {
	n.group_ = make_fixed(context->create_group(row, {.width_ = get_width(), .height_ = Widgets::k_page_height}));
	context->set_layout(n.group_, Widgets::row(k_gap));
	build();
}

void stop() {
	if(n.group_)
		context->destroy(n.group_);
	n = {};
}

}
