#include "app/views/plugin_items.hpp"
#include "app/views/clock_view.hpp"

#include <chrono>
#include <cmath>
#include <format>
#include <string>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"
#include "backend/timer.hpp"
#include "graphics/text.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_alone_width{static_cast<float>(Island::k_rest_width)};
constexpr float k_cover_gap{9.f};
constexpr float k_date_gap{8.f};
constexpr float k_end{15.f}; // from the date to the end of the pill
constexpr float k_side{18.f}; // around the time and the plugins beside it
constexpr float k_plugin_gap{12.f};
constexpr float k_time_x{MusicParts::k_pill_art_margin + MusicParts::k_pill_art + k_cover_gap};

struct Label {
	Handle cell_{}; // as high as the page, so the text in it is centered
	Handle text_{};
	string shown_{};
	float  width_{};
};

Object::Context*   context{};
FontHandle         font{};
Handle             page{};
Handle             rest{}; // time and date
Label              time_label{};
Label              date_label{};
PluginItems        plugins{};
Handle             plugin_row{};
float              plugin_width{}; // 0 while none is shown
MusicParts::Cover  cover{};
bool               has_music{};
Timer::EventHandle next_tick{};

void (*on_resize)(){};

Label make_label(const Color& color) {
	Label label{};
	label.cell_ = context->create_group(rest, {.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = Widgets::k_page_height});
	context->set_layout(label.cell_, Widgets::row(0.f));
	context->set_size_mode(label.cell_, Object::Axis::Horizontal, Object::SizeMode::Fit);
	label.text_ = Widgets::make_text(*context, label.cell_, font, color);
	return label;
}

void show(Label& label, string text) {
	if(text == label.shown_)
		return;
	label.width_ = ceil(Text::draw(text, font).advance_x_);
	label.shown_ = std::move(text);
	context->text(label.text_).set_text(label.shown_);
}

// "Fri Dec 25", like the Mac's menu bar.
string format_date() {
	const auto today{chrono::floor<chrono::days>(chrono::current_zone()->to_local(chrono::system_clock::now()))};
	return format("{:%a %b} {}", today, static_cast<unsigned>(chrono::year_month_day{today}.day()));
}

void place(Handle h, float x, bool should_animate) {
	if(should_animate) {
		// The spring the pill itself takes for this change.
		context->animate(Object::SAnimDesc{
			.h_ = h, .to_ = x, .s_ = has_music ? Springs::k_expand : Springs::k_collapse, .delay_ = 0.f, .p_ = Prop::X});
		return;
	}
	context->cancel_animation(h, Prop::X);
	context->set_prop(h, Prop::X, x);
}

void place_all(bool should_animate) {
	const float left{ClockView::get_width() * -.5f};
	const float time_x{has_music ? left + k_time_x : plugin_width > 0.f ? left + k_side : round(time_label.width_ * -.5f)};
	place(time_label.cell_, time_x, should_animate);
	place(date_label.cell_, time_x + time_label.width_ + k_date_gap, should_animate);
	place(plugin_row, time_x + time_label.width_ + (has_music ? k_date_gap + date_label.width_ : 0.f) + k_plugin_gap, should_animate);
	if(cover.group_)
		context->set_prop(cover.group_, Prop::X, left + MusicParts::k_pill_art_margin);

	const float opacity{has_music ? 1.f : 0.f};
	if(should_animate) {
		context->animate(Object::TAnimDesc{
			.h_ = date_label.cell_, .to_ = opacity, .t_ = Timings::k_content_in, .delay_ = 0.f, .p_ = Prop::Opacity});
	} else {
		context->cancel_animation(date_label.cell_, Prop::Opacity);
		context->set_opacity(date_label.cell_, opacity);
	}
}

void measure_plugins() {
	context->set_visible(plugin_row, plugins.has_visible());
	context->layout();
	plugin_width = plugins.has_visible() ? ceil(context->get_frame(plugin_row).width_) : 0.f;
}

void update() {
	show(time_label, Widgets::format_time());
	show(date_label, format_date());
}

void schedule_next_tick();

void on_tick() {
	next_tick = {};
	const float width{ClockView::get_width()};
	update();
	place_all(false);
	if(ClockView::get_width() != width)
		on_resize();
	schedule_next_tick();
}

void schedule_next_tick() {
	using namespace chrono;
	const auto now{system_clock::now()};
	const auto next{floor<minutes>(now) + minutes{1}};
	next_tick = Api::push_event(duration_cast<microseconds>(next - now), on_tick, 0);
}

}

namespace ClockView {

void start(Object::Context& ctx, Handle arg_page, FontHandle arg_font, bool arg_has_music, void (*arg_on_resize)()) {
	stop();
	context    = &ctx;
	page       = arg_page;
	font       = arg_font;
	has_music  = arg_has_music;
	on_resize  = arg_on_resize;
	rest       = ctx.create_group(page, {.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = Widgets::k_page_height});
	time_label = make_label(Panel::k_primary);
	date_label = make_label(Panel::k_secondary);
	plugin_row = ctx.create_group(rest, {.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = Widgets::k_page_height});
	ctx.set_layout(plugin_row, Widgets::row(k_plugin_gap));
	ctx.set_size_mode(plugin_row, Object::Axis::Horizontal, Object::SizeMode::Fit);
	plugins.start(ctx, plugin_row, font, Plugins::Place::Pill);
	measure_plugins();
	update();
	place_all(false);
	schedule_next_tick();
}

void refresh_plugins() {
	if(!rest || !plugins.refresh())
		return;
	const float width{get_width()};
	measure_plugins();
	place_all(false);
	if(get_width() != width)
		on_resize();
}

string get_plugin_at(float x) {
	return rest ? plugins.get_at(x, k_plugin_gap * .5f) : string{};
}

bool has_margin() {
	return !has_music && plugin_width == 0.f;
}

void stop() {
	Api::cancel_event(next_tick);
	next_tick = {};
	if(!rest)
		return;
	show_own_cover(false);
	plugins.stop();
	plugin_width = 0.f;
	context->destroy(rest);
	rest = plugin_row = {};
	time_label = {};
	date_label = {};
}

bool is_alive() {
	return static_cast<bool>(rest);
}

void set_music(bool arg_has_music, bool should_animate) {
	has_music = arg_has_music;
	place_all(should_animate);
}

float get_width() {
	// Even, so that the middle of the pill is a whole pixel.
	const float extra{plugin_width > 0.f ? k_plugin_gap + plugin_width : 0.f};
	if(!is_alive() || has_margin())
		return k_alone_width;
	return 2.f * ceil((has_music ? k_time_x + time_label.width_ + k_date_gap + date_label.width_ + extra + k_end
								 : max(k_side + time_label.width_ + extra + k_side, k_alone_width)) * .5f);
}

MusicParts::Layout get_cover_layout() {
	MusicParts::Layout layout{MusicParts::k_pill};
	layout.art_.x_    = get_width() * -.5f + MusicParts::k_pill_art_margin;
	layout.bars_x_    = get_width() * .5f - MusicParts::k_pill_bars_margin - Widgets::bars_width(layout.bars_) * .5f;
	layout.has_bars_  = false;
	return layout;
}

void show_own_cover(bool is_shown) {
	if(is_shown == static_cast<bool>(cover.group_))
		return;
	if(!is_shown) {
		context->destroy(cover.group_);
		cover = {};
		return;
	}
	cover = MusicParts::make_pill_cover(*context, page);
	context->set_prop(cover.group_, Prop::X, get_width() * -.5f + MusicParts::k_pill_art_margin);
}

void refresh_own_cover() {
	if(cover.group_)
		MusicParts::refresh_cover(*context, cover);
}

Handle get_rest() {
	return rest;
}

}
