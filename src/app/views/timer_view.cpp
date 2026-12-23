#include "app/views/timer_view.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>

#include <xkbcommon/xkbcommon-keysyms.h>

#include "app/API.hpp"
#include "app/clock_math.hpp"
#include "app/clock_tools.hpp"
#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "app/views/digits.hpp"
#include "app/views/palette.hpp"
#include "app/views/panel.hpp"
#include "app/views/status_items.hpp"
#include "app/views/widgets.hpp"
#include "backend/sysinfo/chime.hpp"
#include "backend/timer.hpp"
#include "graphics/image.hpp"
#include "graphics/renderer.hpp"
#include "scene/animation.hpp"

using namespace std;
using namespace std::chrono;
using ClockTools::Phase;
using Object::EventType;
using Object::Handle;

namespace {

constexpr float k_width{TimerView::k_width};
constexpr float k_padding{16.f};
constexpr float k_gap{8.f};

constexpr float k_switch_y{14.f};
constexpr float k_switch_width{208.f};
constexpr float k_switch_height{28.f};
constexpr float k_switch_inset{2.f};
constexpr float k_thumb_width{k_switch_width * .5f - k_switch_inset};
constexpr float k_body_y{k_switch_y + k_switch_height};

constexpr float k_button{52.f};
constexpr float k_button_icon{22.f};
constexpr float k_right_x{k_width - k_padding - k_button};
constexpr float k_pressed_scale{.92f};
constexpr float k_hover_scale{1.03f};
constexpr float k_pop_scale{.7f}; // a glyph that replaced another one grows from here
constexpr float k_disabled{.4f};

constexpr float k_ring{140.f};
constexpr float k_ring_line{6.f};
constexpr float k_ring_y{k_body_y + k_gap};
constexpr float k_ring_center{k_ring_y + k_ring * .5f};
constexpr float k_ring_inside{k_ring - 2.f * (k_ring_line + k_gap)}; // room for the time
constexpr float k_caption_y{k_ring_center + 24.f};
constexpr float k_caption_height{16.f};
constexpr float k_countdown_height{k_ring_y + k_ring + k_padding};

constexpr float k_wheel_height{116.f};
constexpr float k_wheel_width{k_right_x - k_padding - 12.f};
constexpr float k_column_width{k_wheel_width / 3.f};
constexpr float k_row{38.f};
constexpr float k_band_radius{12.f};
constexpr float k_band_inset{3.f};
constexpr float k_number_right{49.f}; // right edge of the digits in their column
constexpr float k_unit_x{k_number_right + 5.f};
constexpr float k_unit_width{30.f};
constexpr float k_wheel_curve{1.9f};  // rows from the middle to where the wheel turns away
constexpr float k_neighbor_opacity{.34f};
constexpr float k_scroll_step{15.f};  // scroll distance of one number: a notch of a mouse wheel
constexpr float k_fling_time{.14f};   // seconds of its speed a released wheel still travels
constexpr float k_fling_most{30.f};
constexpr auto  k_fling_stale{60ms};  // a pointer that rested this long before the release does not throw the wheel

constexpr float k_presets_y{k_ring_center + k_wheel_height * .5f + 12.f};
constexpr float k_preset_height{32.f};
constexpr array k_presets{1, 5, 10, 15, 25}; // minutes
constexpr float k_preset_width{
	(k_width - 2.f * k_padding - k_gap * static_cast<float>(k_presets.size() - 1)) / static_cast<float>(k_presets.size())};
constexpr float k_setup_height{k_presets_y + k_preset_height + k_padding};

constexpr float k_stopwatch_center{k_body_y + k_padding + k_button * .5f};
constexpr float k_laps_y{k_stopwatch_center + k_button * .5f + 10.f};
constexpr float k_lap_height{28.f};
constexpr float k_lap_inset{k_padding + 10.f};
constexpr float k_line{1.f};

constexpr float k_alert_height{84.f};
constexpr float k_alert_ring_line{4.f};
constexpr float k_alert_text_x{k_padding + k_button + 12.f};
constexpr float k_alert_line{20.f};
constexpr float k_banner_button{36.f};
constexpr float k_banner_icon{16.f};
constexpr float k_banner_glyph{18.f};

constexpr seconds k_most_settable{24h - 1s};
constexpr auto    k_drag_retry{200ms}; // an alert waits for the end of a drag

enum class Scene : uint8_t {
	None,
	Setup,
	Countdown,
	Stopwatch,
	Alert,
};

enum class Action : uint8_t {
	Primary,
	Secondary,
	AlertStop,
	AlertAgain,
};

enum class Look : uint8_t {
	Solid,  // orange with a dark glyph
	Tinted, // orange glyph on faint orange
	Plain,
};

struct Button {
	Handle      box_{}, icon_{};
	string_view glyph_{};
	Look        look_{};
};

// A wheel turns without end: index counts on, the number shown is its remainder.
struct Wheel {
	struct Row {
		Handle box_{}, text_{};
		int    index_{};
	};

	static constexpr int k_rows{5};

	Handle             view_{};
	Handle             driver_{}; // its Y is how far the wheel has turned, in pixels; springs move it
	array<Row, k_rows> rows_{};
	int                count_{};
	int                index_{}; // where it is or is heading
	float              shown_{};
	float              grab_{};
	float              speed_{}; // of the pointer, pixels per second
	float              scrolled_{};
	steady_clock::time_point moved_at_{};
};

struct Nodes {
	Handle content_{}, header_{}, thumb_{};
	array<Handle, 2> tabs_{};
	Handle body_{};
	Handle ring_{}, caption_{};
	Handle selection_{};
	Handle laps_{};
	Button primary_{}, secondary_{};
};

Object::Context*  context{};
Handle            page{};
TimerView::Fonts  fonts{};
FontHandle        big_font{}, large_font{}; // loaded only while the page is open
Digits::Metrics   big{}, large{};
Nodes             n{};
Digits            digits{};
bool              is_large{};
array<Wheel, 3>   wheels{};
size_t            column{1}; // the one keys go to
int               typed{};   // digits typed into it so far
Scene             scene{Scene::None};
TimerView::Tab    tab{TimerView::Tab::Timer};
seconds           chosen{5min};
bool              has_opened_itself{}; // for the alert; closes itself again too
bool              was_ringing{};
Timer::EventHandle retry_timer{};
Handle            banner{};

constexpr size_t k_hours{0};
constexpr size_t k_minutes{1};
constexpr size_t k_seconds{2};

void spring(const Handle h, const Prop p, const float to, const Spring& s = Springs::k_smooth) {
	context->animate(Object::SAnimDesc{.h_ = h, .to_ = to, .s_ = s, .p_ = p});
}

void fade(const Handle h, const float to, const Timing& t, const float delay = 0.f) {
	context->animate(Object::TAnimDesc{.h_ = h, .to_ = to, .t_ = t, .delay_ = delay, .p_ = Prop::Opacity});
}

void fade_away(const Handle h) {
	const Handle ghost{context->make_ghost(h)};
	context->animate(Object::TAnimDesc{
		.h_       = ghost,
		.to_      = 0.f,
		.t_       = Timings::k_content_out,
		.p_       = Prop::Opacity,
		.on_done_ = [ghost] { context->destroy(ghost); },
	});
}

Handle make_label(const Handle parent, const Frame& frame, const FontHandle font, const Color& color, const string_view text,
	const Object::Justify justify = Object::Justify::Center) {
	const Handle       box{context->create_group(parent, frame)};
	Object::LayoutData layout{Widgets::row(0.f)};
	layout.justify_ = justify;
	context->set_layout(box, layout);
	const Handle label{Widgets::make_text(*context, box, font, color)};
	context->text(label).set_text(text);
	return label;
}

Handle make_icon(const Handle parent, const float size) {
	const Handle h{context->create_image(parent, Object::ImageDesc{.frame_ = {.width_ = size, .height_ = size}})};
	context->set_size_mode(h, Object::Axis::Horizontal, Object::SizeMode::Fixed);
	context->set_size_mode(h, Object::Axis::Vertical, Object::SizeMode::Fixed);
	return h;
}

void load_icon(const Handle image, const string_view glyph) {
	const float scale{Renderer::get_text_scale()};
	const auto  path{format("{}/glyph-icons/{}.png", ANGLAND_RESOURCE_DIR, glyph)};
	const float size{context->get_frame(image).width_};
	if(const auto px{Image::load_strip(path.c_str(), 1, static_cast<int>(lround(size * scale)))})
		context->image(image).set_pixels(px->width_, px->height_, px->format_, px->data_, scale);
}

void press(Action action);

// The press spring every button shares.
void on_feel(const Object::Event& e) {
	const Handle h{e.target_};
	const bool   is_over{context->get_hovered() == h};
	spring(h, Prop::Scale, e.type_ == EventType::Press ? k_pressed_scale : is_over ? k_hover_scale : 1.f, Springs::k_press);
}

void add_feel(const Handle h) {
	context->on(h, EventType::Press | EventType::Release | EventType::HoverEnter | EventType::HoverLeave, on_feel);
}

Button make_button(const Handle parent, const Action action, const float x, const float y, const float size, const float icon_size) {
	Button b{};
	b.box_ = context->create_rect(parent,
		Object::RectDesc{.frame_ = {.x_ = x, .y_ = y, .width_ = size, .height_ = size}, .radius_ = size * .5f});
	context->set_layout(b.box_, Widgets::row(0.f));
	context->set_tag(b.box_, to_underlying(action));
	b.icon_ = make_icon(b.box_, icon_size);
	add_feel(b.box_);
	context->on_click(b.box_, [](const Object::Event& e) {
		if(e.button_ == Object::Button::Left)
			press(static_cast<Action>(e.tag_));
	});
	return b;
}

void dress(Button& b, const string_view glyph, const Look look) {
	b.look_ = look;
	context->rect(b.box_).set_color(look == Look::Solid ? Palette::k_orange
			: look == Look::Tinted                        ? Palette::k_orange_soft
														  : Panel::k_fill_hover);
	context->image(b.icon_).set_tint(look == Look::Solid ? Palette::k_on_orange
			: look == Look::Tinted                         ? Palette::k_orange
														   : Color::k_white);
	if(glyph == b.glyph_)
		return;
	const bool is_change{!b.glyph_.empty()};
	b.glyph_ = glyph;
	load_icon(b.icon_, glyph);
	if(is_change) {
		context->set_scale(b.icon_, k_pop_scale);
		spring(b.icon_, Prop::Scale, 1.f, Springs::k_snappy);
	}
}

// The two round buttons stay the same objects in every scene; they travel to where the next one needs them.
void place(const Button& b, const float x, const float center_y, const bool is_shown, const bool should_animate) {
	const float y{center_y - k_button * .5f};
	if(!is_shown) {
		if(should_animate)
			fade(b.box_, 0.f, Timings::k_content_out);
		else
			context->set_opacity(b.box_, 0.f);
		return;
	}
	const bool was_shown{context->get_prop(b.box_, Prop::Opacity).value_or(0.f) > 0.f};
	Widgets::move_to(*context, b.box_, Prop::X, x, should_animate && was_shown);
	Widgets::move_to(*context, b.box_, Prop::Y, y, should_animate && was_shown);
	if(should_animate)
		fade(b.box_, 1.f, Timings::k_content_in, was_shown ? 0.f : Timings::k_content_in_delay);
	else
		context->set_opacity(b.box_, 1.f);
}

// Clicks between the controls must not fall through to the island, which would close the page.
void make_guard(const Handle parent, const Frame& frame) {
	context->set_clickable(context->create_group(parent, frame), true);
}

int wrap(const int value, const int count) {
	return (value % count + count) % count;
}

int get_value(const size_t i) {
	return wrap(wheels[i].index_, wheels[i].count_);
}

seconds get_chosen() {
	return hours{get_value(k_hours)} + minutes{get_value(k_minutes)} + seconds{get_value(k_seconds)};
}

float get_turn(const Wheel& w) {
	return context->get_prop(w.driver_, Prop::Y).value_or(0.f) / k_row;
}

void refresh_start() {
	chosen = get_chosen();
	fade(n.primary_.box_, chosen > 0s ? 1.f : k_disabled, Timings::k_quick);
}

void turn_to(Wheel& w, const int index, const Spring& s = Springs::k_snappy, const float speed = 0.f) {
	w.index_ = index;
	context->animate(Object::SAnimDesc{
		.h_ = w.driver_, .to_ = static_cast<float>(index) * k_row, .s_ = s, .p_ = Prop::Y, .velocity_ = speed});
	refresh_start();
}

// Takes the shorter way around.
void set_value(const size_t i, const int value) {
	Wheel& w{wheels[i]};
	int    way{wrap(value - w.index_, w.count_)};
	if(way > w.count_ / 2)
		way -= w.count_;
	turn_to(w, w.index_ + way);
}

void select_column(const size_t i) {
	typed = 0;
	if(exchange(column, i) != i)
		spring(n.selection_, Prop::X, static_cast<float>(i) * k_column_width + k_band_inset);
}

void type(const int digit) {
	const int value{typed == 1 ? get_value(column) * 10 + digit : digit};
	if(column == k_hours && value > 23) {
		typed = 1;
		set_value(column, digit);
		return;
	}
	typed = typed == 1 ? 2 : 1;
	// 90 minutes are an hour and a half, 90 seconds a minute and a half.
	if(value >= 60) {
		const size_t  higher{column - 1};
		const int     sum{get_value(higher) + 1};
		if(sum < wheels[higher].count_)
			set_value(higher, sum);
	}
	set_value(column, value % 60);
	if(typed == 2 && column < k_seconds)
		select_column(column + 1);
	else if(typed == 2)
		typed = 0;
}

void follow_wheel(Wheel& w) {
	const float turn{get_turn(w)};
	if(turn == w.shown_)
		return;
	w.shown_ = turn;
	const int first{static_cast<int>(lround(turn)) - Wheel::k_rows / 2};
	for(int i{first}; i < first + Wheel::k_rows; ++i) {
		Wheel::Row& row{w.rows_[static_cast<size_t>(wrap(i, Wheel::k_rows))]};
		if(row.index_ != i) {
			row.index_ = i;
			context->text(row.text_).set_text(format("{}", wrap(i, w.count_)));
		}
		// Larger numbers come from above, so up means more for keys, the mouse wheel and the eye alike.
		const float off{static_cast<float>(i) - turn};
		const float distance{abs(off)};
		const float bent{k_wheel_curve * sin(clamp(off / k_wheel_curve, -numbers::pi_v<float> / 2.f, numbers::pi_v<float> / 2.f))};
		context->set_pos(row.box_, 0.f, (k_wheel_height - k_row) * .5f - bent * k_row);
		context->set_opacity(row.box_,
			distance < 1.f ? lerp(1.f, k_neighbor_opacity, distance) : max(0.f, k_neighbor_opacity * (2.f - distance)));
	}
}

void on_wheel(const Object::Event& e) {
	const size_t i{e.tag_};
	Wheel&       w{wheels[i]};
	select_column(i);
	switch(e.type_) {
		case EventType::Scroll: {
			if((e.dy_ > 0.f) != (w.scrolled_ > 0.f))
				w.scrolled_ = 0.f;
			w.scrolled_ += e.dy_;
			const int steps{static_cast<int>(w.scrolled_ / k_scroll_step)};
			w.scrolled_ -= static_cast<float>(steps) * k_scroll_step;
			if(steps != 0)
				turn_to(w, w.index_ - steps);
			break;
		}
		case EventType::DragStart:
			context->cancel_animation(w.driver_, Prop::Y);
			w.grab_     = get_turn(w) * k_row - (e.y_ - e.dy_);
			w.speed_    = 0.f;
			w.moved_at_ = steady_clock::now();
			context->set_prop(w.driver_, Prop::Y, w.grab_ + e.y_);
			break;
		case EventType::Drag: {
			const auto  now{steady_clock::now()};
			const float dt{max(duration<float>{now - w.moved_at_}.count(), .001f)};
			w.moved_at_ = now;
			w.speed_    = lerp(w.speed_, e.dy_ / dt, min(1.f, dt * 30.f)); // averaged over about the last 30 ms
			context->set_prop(w.driver_, Prop::Y, w.grab_ + e.y_);
			w.index_ = static_cast<int>(lround(get_turn(w)));
			break;
		}
		case EventType::DragEnd: {
			if(steady_clock::now() - w.moved_at_ > k_fling_stale)
				w.speed_ = 0.f;
			const float fling{clamp(w.speed_ * k_fling_time / k_row, -k_fling_most, k_fling_most)};
			turn_to(w, static_cast<int>(lround(get_turn(w) + fling)), Springs::k_gentle, w.speed_);
			break;
		}
		case EventType::Click: {
			// A click on a number above or below the middle brings it there.
			const Frame f{context->get_absolute_frame(w.view_)};
			const float rows{(f.y_ + f.height_ * .5f - e.y_) / k_row};
			turn_to(w, w.index_ + static_cast<int>(lround(clamp(rows, -1.f, 1.f))));
			break;
		}
		default:
			break;
	}
	Island::request_redraw(true);
}

void build_wheels() {
	const Handle area{context->create_group(n.body_,
		{.x_ = k_padding, .y_ = k_ring_center - k_wheel_height * .5f, .width_ = k_wheel_width, .height_ = k_wheel_height})};
	const float band_y{(k_wheel_height - k_row) * .5f};
	context->create_rect(area,
		Object::RectDesc{
			.frame_ = {.y_ = band_y, .width_ = k_wheel_width, .height_ = k_row}, .color_ = Panel::k_fill, .radius_ = k_band_radius});
	n.selection_ = context->create_rect(area,
		Object::RectDesc{
			.frame_  = {.x_ = static_cast<float>(column) * k_column_width + k_band_inset,
						.y_      = band_y + k_band_inset,
						.width_  = k_column_width - 2.f * k_band_inset,
						.height_ = k_row - 2.f * k_band_inset},
			.color_  = Panel::k_fill_hover,
			.radius_ = k_band_radius - k_band_inset,
		});

	constexpr array<string_view, 3> k_units{"h", "min", "s"};
	constexpr array                 k_counts{24, 60, 60};
	const array<int, 3>             start{
		static_cast<int>(chosen / 1h), static_cast<int>(chosen / 1min % 60), static_cast<int>(chosen / 1s % 60)};
	for(size_t i{}; i < wheels.size(); ++i) {
		Wheel& w{wheels[i]};
		w       = {.count_ = k_counts[i], .index_ = start[i], .shown_ = numeric_limits<float>::quiet_NaN()};
		w.view_ = context->create_group(area,
			{.x_ = static_cast<float>(i) * k_column_width, .width_ = k_column_width, .height_ = k_wheel_height});
		context->set_clip(w.view_, true);
		w.driver_ = context->create_group(w.view_, {.y_ = static_cast<float>(w.index_) * k_row, .height_ = 0.f});
		for(Wheel::Row& row : w.rows_) {
			row.index_ = numeric_limits<int>::min();
			row.box_   = context->create_group(w.view_, {.width_ = k_number_right, .height_ = k_row});
			Object::LayoutData layout{Widgets::row(0.f)};
			layout.justify_ = Object::Justify::End;
			context->set_layout(row.box_, layout);
			row.text_ = Widgets::make_text(*context, row.box_, large_font, Color::k_white);
		}
		make_label(w.view_, {.x_ = k_unit_x, .y_ = band_y + 1.f, .width_ = k_unit_width, .height_ = k_row}, fonts.body_,
			Panel::k_secondary, k_units[i], Object::Justify::Start);
		context->set_tag(w.view_, static_cast<uint32_t>(i));
		context->on(w.view_,
			EventType::Click | EventType::DragStart | EventType::Drag | EventType::DragEnd | EventType::Scroll, on_wheel);
		follow_wheel(w);
	}
}

void build_presets() {
	for(size_t i{}; i < k_presets.size(); ++i) {
		const Handle chip{context->create_rect(n.body_,
			Object::RectDesc{
				.frame_  = {.x_ = k_padding + static_cast<float>(i) * (k_preset_width + k_gap),
							.y_      = k_presets_y,
							.width_  = k_preset_width,
							.height_ = k_preset_height},
				.color_  = Panel::k_fill,
				.radius_ = k_preset_height * .5f,
			})};
		context->set_layout(chip, Widgets::row(0.f));
		context->text(Widgets::make_text(*context, chip, fonts.body_, Color::k_white)).set_text(format("{} min", k_presets[i]));
		context->set_tag(chip, static_cast<uint32_t>(k_presets[i]));
		add_feel(chip);
		context->on_click(chip, [](const Object::Event& e) {
			if(e.button_ == Object::Button::Left)
				ClockTools::start_countdown(minutes{e.tag_});
		});
	}
}

// Shows the time in the middle of `frame`, as large as fits.
void show_time(const Frame& frame, const string text) {
	const bool should_be_large{Digits::get_width(text, big) > frame.width_};
	if(!digits.get_box() || is_large != should_be_large) {
		if(digits.get_box())
			context->destroy(context->parent(digits.get_box()));
		is_large = should_be_large;
		const Handle box{context->create_group(n.body_, frame)};
		context->set_layout(box, Widgets::row(0.f));
		digits.start(*context, box, is_large ? large_font : big_font, is_large ? large : big, Color::k_white);
	}
	digits.set_text(text);
}

void build_countdown() {
	n.ring_ = context->create_ring(n.body_,
		Object::RingDesc{
			.frame_     = {.x_ = (k_width - k_ring) * .5f, .y_ = k_ring_y, .width_ = k_ring, .height_ = k_ring},
			.color_     = Palette::k_orange,
			.track_     = Palette::k_orange_soft,
			.thickness_ = k_ring_line,
		});
	n.caption_ = make_label(n.body_,
		{.x_ = (k_width - k_ring_inside) * .5f, .y_ = k_caption_y, .width_ = k_ring_inside, .height_ = k_caption_height},
		fonts.caption_, Panel::k_secondary, "");
}

void build_laps(const bool should_animate) {
	if(n.laps_)
		context->destroy(n.laps_);
	const auto  laps{ClockTools::get_laps()};
	const float height{static_cast<float>(laps.size()) * k_lap_height};
	n.laps_ = context->create_group(n.body_, {.y_ = k_laps_y, .width_ = k_width, .height_ = height});
	context->set_clip(n.laps_, true);
	const Handle list{context->create_group(n.laps_, {.width_ = k_width, .height_ = height})};
	const float  width{k_width - 2.f * k_lap_inset};
	float        y{};
	for(const ClockTools::Lap& lap : laps) {
		context->create_rect(list,
			Object::RectDesc{.frame_ = {.x_ = k_lap_inset, .y_ = y, .width_ = width, .height_ = k_line}, .color_ = Panel::k_fill});
		const Frame row{.x_ = k_lap_inset, .y_ = y, .width_ = width, .height_ = k_lap_height};
		make_label(list, row, fonts.body_, Panel::k_secondary, format("Lap {}", lap.number_), Object::Justify::Start);
		make_label(list, row, fonts.body_, Color::k_white, ClockMath::format_hundredths(lap.time_), Object::Justify::End);
		y += k_lap_height;
	}
	if(!should_animate || laps.empty())
		return;
	// The new lap pushes the others down.
	context->set_pos(list, 0.f, -k_lap_height);
	spring(list, Prop::Y, 0.f);
}

// The bell in a full ring, the title and the length.
void build_alert_text(const Handle parent, const Frame& ring, const float ring_line, const float glyph, const float text_x,
	const bool is_one_line) {
	const Handle circle{context->create_ring(parent,
		Object::RingDesc{.frame_ = ring, .color_ = Palette::k_orange, .progress_ = 1.f, .thickness_ = ring_line})};
	context->set_layout(circle, Widgets::row(0.f));
	const Handle bell{make_icon(circle, glyph)};
	context->image(bell).set_tint(Palette::k_orange);
	load_icon(bell, "alarm");

	const string length{ClockMath::format_length(ClockTools::get_countdown_length())};
	const float  center{ring.y_ + ring.height_ * .5f};
	const float  width{context->get_frame(parent).width_ - text_x};
	const Handle box{context->create_group(parent,
		{.x_ = text_x, .y_ = center - k_alert_line, .width_ = width, .height_ = 2.f * k_alert_line})};
	Object::LayoutData layout{.spacing_ = is_one_line ? k_gap : 1.f};
	layout.dir_     = is_one_line ? Object::Direction::Row : Object::Direction::Column;
	layout.align_   = is_one_line ? Object::Alignment::Center : Object::Alignment::Start;
	layout.justify_ = is_one_line ? Object::Justify::Start : Object::Justify::Center;
	context->set_layout(box, layout);
	context->text(Widgets::make_text(*context, box, fonts.title_, Color::k_white)).set_text("Timer");
	context->text(Widgets::make_text(*context, box, fonts.body_, Palette::k_orange)).set_text(length);
}

void build_header() {
	n.header_ = context->create_rect(n.content_,
		Object::RectDesc{
			.frame_  = {.x_ = (k_width - k_switch_width) * .5f, .y_ = k_switch_y, .width_ = k_switch_width, .height_ = k_switch_height},
			.color_  = Panel::k_fill,
			.radius_ = k_switch_height * .5f,
		});
	context->set_clickable(n.header_, true);
	const float thumb_height{k_switch_height - 2.f * k_switch_inset};
	n.thumb_ = context->create_rect(n.header_,
		Object::RectDesc{
			.frame_  = {.x_ = k_switch_inset, .y_ = k_switch_inset, .width_ = k_thumb_width, .height_ = thumb_height},
			.color_  = Panel::k_fill_hover,
			.radius_ = thumb_height * .5f,
		});
	constexpr array<string_view, 2> k_names{"Timer", "Stopwatch"};
	for(size_t i{}; i < k_names.size(); ++i) {
		const Handle half{context->create_group(n.header_,
			{.x_ = static_cast<float>(i) * k_switch_width * .5f, .width_ = k_switch_width * .5f, .height_ = k_switch_height})};
		context->set_layout(half, Widgets::row(0.f));
		context->set_tag(half, static_cast<uint32_t>(i));
		n.tabs_[i] = Widgets::make_text(*context, half, fonts.body_, Color::k_white);
		context->text(n.tabs_[i]).set_text(k_names[i]);
		context->on_click(half, [](const Object::Event& e) { TimerView::select(static_cast<TimerView::Tab>(e.tag_)); });
	}
}

void refresh_header(const bool should_animate) {
	const auto selected{static_cast<size_t>(tab)};
	Widgets::move_to(*context, n.thumb_, Prop::X, k_switch_inset + static_cast<float>(selected) * k_thumb_width, should_animate);
	const array is_busy{ClockTools::get_countdown_phase() != Phase::Idle, ClockTools::get_stopwatch_phase() == Phase::Running};
	for(size_t i{}; i < n.tabs_.size(); ++i)
		context->text(n.tabs_[i]).set_color(i == selected ? Color::k_white : is_busy[i] ? Palette::k_orange : Panel::k_secondary);
}

void refresh_time() {
	if(scene == Scene::Countdown) {
		const auto left{ClockTools::get_countdown_left()};
		show_time({.x_ = (k_width - k_ring_inside) * .5f, .y_ = k_ring_y, .width_ = k_ring_inside, .height_ = k_ring},
			ClockMath::format_clock(ClockMath::to_shown_left(left)));
		context->ring(n.ring_).set_progress(duration<float>{left} / duration<float>{ClockTools::get_countdown_length()});
	} else if(scene == Scene::Stopwatch) {
		constexpr float k_left{k_padding + k_button + k_gap};
		show_time({.x_ = k_left, .y_ = k_body_y + k_padding, .width_ = k_width - 2.f * k_left, .height_ = k_button},
			ClockMath::format_hundredths(ClockTools::get_stopwatch_time()));
	}
}

// Everything but the time: the buttons and texts that change when something starts, stops or is reset.
void refresh_controls(const bool should_animate) {
	refresh_header(should_animate);
	const float left{k_padding};
	switch(scene) {
		case Scene::Setup:
			dress(n.primary_, "play", Look::Solid);
			place(n.primary_, k_right_x, k_ring_center, true, should_animate);
			place(n.secondary_, left, k_ring_center, false, should_animate);
			refresh_start();
			break;
		case Scene::Countdown: {
			const bool is_running{ClockTools::get_countdown_phase() == Phase::Running};
			dress(n.primary_, is_running ? "pause" : "play", Look::Tinted);
			dress(n.secondary_, "cross", Look::Plain);
			place(n.primary_, k_right_x, k_ring_center, true, should_animate);
			place(n.secondary_, left, k_ring_center, true, should_animate);
			const auto end{system_clock::now() + duration_cast<system_clock::duration>(ClockTools::get_countdown_left())};
			context->text(n.caption_).set_text(is_running ? "Ends " + Widgets::format_time(end) : "Paused");
			digits.set_color(is_running ? Color::k_white : Panel::k_secondary);
			break;
		}
		case Scene::Stopwatch: {
			const Phase phase{ClockTools::get_stopwatch_phase()};
			dress(n.primary_, phase == Phase::Running ? "pause" : "play", phase == Phase::Running ? Look::Tinted : Look::Solid);
			if(phase != Phase::Idle)
				dress(n.secondary_, phase == Phase::Running ? "lap" : "again", Look::Plain);
			place(n.primary_, k_right_x, k_stopwatch_center, true, should_animate);
			place(n.secondary_, left, k_stopwatch_center, phase != Phase::Idle, should_animate);
			break;
		}
		case Scene::Alert:
			dress(n.primary_, "cross", Look::Solid);
			dress(n.secondary_, "again", Look::Plain);
			place(n.primary_, k_right_x, k_alert_height * .5f, true, should_animate);
			place(n.secondary_, k_right_x - k_gap - k_button, k_alert_height * .5f, true, should_animate);
			break;
		case Scene::None:
			break;
	}
}

Scene get_wanted_scene() {
	const Phase phase{ClockTools::get_countdown_phase()};
	if(phase == Phase::Ringing)
		return Scene::Alert;
	if(tab == TimerView::Tab::Stopwatch)
		return Scene::Stopwatch;
	return phase == Phase::Idle ? Scene::Setup : Scene::Countdown;
}

void watch() {
	ClockTools::set_watching(ClockTools::Viewer::TimerPage, scene == Scene::Countdown);
	ClockTools::set_watching(ClockTools::Viewer::StopwatchPage, scene == Scene::Stopwatch);
}

void build_scene() {
	n.body_ = context->create_group(n.content_, {.width_ = k_width, .height_ = TimerView::get_height()});
	context->move_to_back(n.body_);
	context->set_visible(n.header_, scene != Scene::Alert);
	n.ring_ = n.caption_ = n.selection_ = n.laps_ = {};
	digits.stop();
	switch(scene) {
		case Scene::Setup:
			make_guard(n.body_,
				{.x_ = k_padding, .y_ = k_switch_y, .width_ = k_width - 2.f * k_padding, .height_ = k_setup_height - k_switch_y - k_padding});
			build_wheels();
			build_presets();
			break;
		case Scene::Countdown:
			build_countdown();
			break;
		case Scene::Stopwatch:
			build_laps(false);
			break;
		case Scene::Alert:
			make_guard(n.body_, {.width_ = k_width, .height_ = k_alert_height});
			build_alert_text(n.body_, {.x_ = k_padding, .y_ = k_padding, .width_ = k_button, .height_ = k_button}, k_alert_ring_line,
				k_button_icon + 2.f, k_alert_text_x, false);
			break;
		case Scene::None:
			break;
	}
	refresh_time();
}

// Brings the page in line with the timers, changing the scene if they ask for another one.
void refresh() {
	const Scene wanted{get_wanted_scene()};
	if(wanted == scene) {
		refresh_controls(true);
		refresh_time();
	} else {
		fade_away(n.body_);
		// On its way to or from the alert the second button would cross the text; it appears in place instead.
		if(wanted == Scene::Alert || scene == Scene::Alert) {
			context->cancel_animation(n.secondary_.box_, Prop::Opacity);
			context->set_opacity(n.secondary_.box_, 0.f);
		}
		scene  = wanted;
		typed  = 0;
		column = k_minutes;
		build_scene();
		context->set_opacity(n.body_, 0.f);
		fade(n.body_, 1.f, Timings::k_content_in, Timings::k_content_in_delay);
		refresh_controls(true);
		StateManager::refresh_size();
	}
	watch();
	Island::request_redraw(true);
}

void press(const Action action) {
	const Phase phase{ClockTools::get_countdown_phase()};
	if(action == Action::AlertStop || (scene == Scene::Alert && action == Action::Primary)) {
		ClockTools::stop_countdown();
	} else if(action == Action::AlertAgain || (scene == Scene::Alert && action == Action::Secondary)) {
		if(phase == Phase::Ringing)
			ClockTools::start_countdown(ClockTools::get_countdown_length());
	} else if(scene == Scene::Setup) {
		if(action == Action::Primary && chosen > 0s)
			ClockTools::start_countdown(chosen);
	} else if(scene == Scene::Countdown) {
		action == Action::Primary ? ClockTools::toggle_countdown() : ClockTools::stop_countdown();
	} else if(scene == Scene::Stopwatch) {
		const bool is_running{ClockTools::get_stopwatch_phase() == Phase::Running};
		if(action == Action::Primary) {
			is_running ? ClockTools::pause_stopwatch() : ClockTools::start_stopwatch();
		} else if(is_running) {
			ClockTools::add_lap();
			build_laps(true);
			StateManager::refresh_size();
		} else {
			ClockTools::reset_stopwatch();
			build_laps(false);
			StateManager::refresh_size();
		}
	}
	Island::request_redraw(true);
}

bool on_setup_key(const Object::KeyEvent& e) {
	switch(e.keysym_) {
		case XKB_KEY_Up:
		case XKB_KEY_KP_Up:
			typed = 0;
			turn_to(wheels[column], wheels[column].index_ + 1);
			return true;
		case XKB_KEY_Down:
		case XKB_KEY_KP_Down:
			typed = 0;
			turn_to(wheels[column], wheels[column].index_ - 1);
			return true;
		case XKB_KEY_Left:
		case XKB_KEY_KP_Left:
			select_column(max<size_t>(column, 1) - 1);
			return true;
		case XKB_KEY_Right:
		case XKB_KEY_KP_Right:
			select_column(min(column + 1, k_seconds));
			return true;
		case XKB_KEY_BackSpace:
		case XKB_KEY_Delete:
			typed = 0;
			set_value(column, 0);
			return true;
		default:
			break;
	}
	if(e.text_.size() != 1 || e.text_[0] < '0' || e.text_[0] > '9')
		return false;
	if(!e.is_repeat_)
		type(e.text_[0] - '0');
	return true;
}

bool on_key(const Object::KeyEvent& e) {
	if(e.is_ctrl_ || e.is_alt_ || e.is_super_)
		return false;
	if(scene == Scene::Setup && on_setup_key(e))
		return true;
	if(e.is_repeat_)
		return false;
	switch(e.keysym_) {
		case XKB_KEY_Return:
		case XKB_KEY_KP_Enter:
		case XKB_KEY_space:
			press(Action::Primary);
			return true;
		case XKB_KEY_Escape:
			if(scene != Scene::Alert)
				return false; // closes the page
			press(Action::Primary);
			return true;
		case XKB_KEY_BackSpace:
		case XKB_KEY_Delete:
			if(scene == Scene::Countdown || (scene == Scene::Stopwatch && ClockTools::get_stopwatch_phase() == Phase::Paused))
				press(Action::Secondary);
			return true;
		case XKB_KEY_l:
		case XKB_KEY_L:
			if(scene == Scene::Stopwatch && ClockTools::get_stopwatch_phase() == Phase::Running)
				press(Action::Secondary);
			return true;
		case XKB_KEY_r:
		case XKB_KEY_R:
			if(scene == Scene::Alert || (scene == Scene::Stopwatch && ClockTools::get_stopwatch_phase() == Phase::Paused))
				press(Action::Secondary);
			return true;
		case XKB_KEY_Tab:
		case XKB_KEY_ISO_Left_Tab:
			if(scene != Scene::Alert)
				TimerView::select(tab == TimerView::Tab::Timer ? TimerView::Tab::Stopwatch : TimerView::Tab::Timer);
			return true;
		default:
			return false;
	}
}

void refresh_sign() {
	const Phase countdown{ClockTools::get_countdown_phase()};
	const Phase stopwatch{ClockTools::get_stopwatch_phase()};
	if(countdown == Phase::Running || countdown == Phase::Paused) {
		const auto left{ClockTools::get_countdown_left()};
		StatusItems::set_clock(StatusItems::Clock{
			.text_      = ClockMath::format_clock(ClockMath::to_shown_left(left)),
			.progress_  = duration<float>{left} / duration<float>{ClockTools::get_countdown_length()},
			.is_paused_ = countdown == Phase::Paused,
		});
	} else if(stopwatch != Phase::Idle) {
		StatusItems::set_clock(StatusItems::Clock{
			.text_         = ClockMath::format_clock(floor<seconds>(ClockTools::get_stopwatch_time())),
			.is_paused_    = stopwatch == Phase::Paused,
			.is_stopwatch_ = true,
		});
	} else {
		StatusItems::set_clock(nullopt);
	}
}

void raise_alert() {
	retry_timer = {};
	if(!TimerView::is_alerting())
		return;
	// Changing the page under a finger that drags it would lose the end of the drag.
	if(StateManager::get_context().is_dragging())
		retry_timer = Timer::push(k_drag_retry, raise_alert, 0.f);
	else if(n.content_)
		refresh();
	else
		StateManager::raise_alert();
}

// The one place the chime asks. Silent is not connected yet (M-060): this becomes Modes::is_silent().
bool should_be_quiet() {
	return false;
}

void on_change(const ClockTools::Change change) {
	refresh_sign();
	if(change == ClockTools::Change::Tick) {
		if(n.content_) {
			refresh_time();
			Island::request_redraw(true);
		}
		return;
	}
	if(ClockTools::get_countdown_phase() == Phase::Running)
		chosen = min(ClockTools::get_countdown_length(), k_most_settable);

	const bool is_ringing{TimerView::is_alerting()};
	if(exchange(was_ringing, is_ringing) == is_ringing) {
		if(n.content_)
			refresh();
	} else if(is_ringing) {
		if(!should_be_quiet())
			SysInfo::Chime::start();
		raise_alert();
	} else {
		SysInfo::Chime::stop();
		Timer::cancel(retry_timer);
		if(n.content_ && !has_opened_itself)
			refresh();
		else
			StateManager::end_alert();
	}
}

}

namespace TimerView {

void init() {
	ClockTools::init(on_change);
}

void shutdown() {
	ClockTools::shutdown();
	SysInfo::Chime::shutdown();
}

void select(const Tab arg_tab) {
	if(exchange(tab, arg_tab) != arg_tab && n.content_)
		refresh();
}

Tab get_tab() {
	return tab;
}

float get_height() {
	switch(scene) {
		case Scene::Countdown:
			return k_countdown_height;
		case Scene::Stopwatch: {
			const auto laps{static_cast<float>(ClockTools::get_laps().size())};
			return k_laps_y + (laps > 0.f ? laps * k_lap_height + k_gap : k_padding - 10.f);
		}
		case Scene::Alert:
			return k_alert_height;
		case Scene::Setup:
		case Scene::None:
			break;
	}
	return k_setup_height;
}

bool is_alerting() {
	return ClockTools::get_countdown_phase() == Phase::Ringing;
}

void start(Object::Context& ctx, const Handle arg_page, const Fonts& arg_fonts) {
	stop();
	context = &ctx;
	page    = arg_page;
	fonts   = arg_fonts;

	big_font   = Api::load_font("Inter", 34, Text::Weight::DemiBold);
	large_font = Api::load_font("Inter", 28, Text::Weight::DemiBold);
	big        = Digits::measure(big_font);
	large      = Digits::measure(large_font);

	scene             = get_wanted_scene();
	has_opened_itself = scene == Scene::Alert;
	typed             = 0;
	column            = k_minutes;

	Object::LayoutData centered{Widgets::row(0.f)};
	centered.align_ = Object::Alignment::Start;
	ctx.set_layout(page, centered);
	ctx.set_clip(page, true);
	n.content_ = ctx.create_group(page, {.width_ = k_width, .height_ = get_height()});
	build_header();
	n.primary_   = make_button(n.content_, Action::Primary, 0.f, 0.f, k_button, k_button_icon);
	n.secondary_ = make_button(n.content_, Action::Secondary, 0.f, 0.f, k_button, k_button_icon);
	build_scene();
	refresh_controls(false);
	watch();

	ctx.on_key(n.content_, on_key);
	ctx.set_focus(n.content_);
}

void stop() {
	if(!n.content_)
		return;
	const Handle content{exchange(n.content_, {})};
	scene = Scene::None;
	watch();
	digits.stop();
	context->destroy(content);
	context->clear_layout(page);
	context->set_clip(page, false);
	n                 = {};
	wheels            = {};
	has_opened_itself = false;
	Api::unload_font(exchange(big_font, {}));
	Api::unload_font(exchange(large_font, {}));
}

void follow() {
	if(scene != Scene::Setup)
		return;
	for(Wheel& w : wheels)
		follow_wheel(w);
}

void start_banner(Object::Context& ctx, const Handle panel, const float y, const float width, const Fonts& arg_fonts) {
	context = &ctx;
	fonts   = arg_fonts;
	banner  = ctx.create_group(panel, {.y_ = y, .width_ = width, .height_ = k_banner_height});
	ctx.set_floating(banner, true);
	make_guard(banner, {.width_ = width, .height_ = k_banner_height});
	ctx.create_rect(banner,
		Object::RectDesc{.frame_ = {.x_ = k_padding, .width_ = width - 2.f * k_padding, .height_ = k_line}, .color_ = Panel::k_fill});
	const float button_y{(k_banner_height - k_banner_button) * .5f};
	build_alert_text(banner, {.x_ = k_padding, .y_ = button_y, .width_ = k_banner_button, .height_ = k_banner_button}, 3.f,
		k_banner_glyph, k_padding + k_banner_button + k_gap, true);
	const float right{width - k_padding - k_banner_button};
	Button      stop{make_button(banner, Action::AlertStop, right, button_y, k_banner_button, k_banner_icon)};
	Button      again{make_button(banner, Action::AlertAgain, right - k_gap - k_banner_button, button_y, k_banner_button, k_banner_icon)};
	dress(stop, "cross", Look::Solid);
	dress(again, "again", Look::Plain);
}

void stop_banner() {
	if(banner && context->is_alive(banner))
		fade_away(banner);
	banner = {};
}

}
