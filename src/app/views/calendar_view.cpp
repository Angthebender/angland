#include "app/views/calendar_view.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include <langinfo.h>
#include <locale.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "app/views/month.hpp"
#include "app/views/widgets.hpp"
#include "backend/timer.hpp"
#include "graphics/text.hpp"
#include "graphics/texture.hpp"
#include "scene/animation.hpp"
#include "utils/page_allocator.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

constexpr float k_row{40.f};
constexpr float k_column{Panel::k_content / 7.f};
constexpr float k_today{36.f};
constexpr float k_weekdays{32.f}; // weekday letters with the space around them
constexpr float k_title_height{32.f};
constexpr float k_title_padding{10.f};
constexpr float k_chevron{14.f};

constexpr float  k_scroll_step{15.f}; // one notch of a wheel
constexpr auto   k_scroll_pause{160ms}; // a touchpad swipe turns pages one by one, not all at once
constexpr size_t k_max_pages{4};

struct Page {
	year_month month_{};
	Handle     group_{};
	float      y_{}; // place on the strip
	float      height_{};
};

struct Nodes {
	Handle content_{};
	Handle title_{};
	Handle viewport_{};
	Handle strip_{}; // months under each other; it slides behind the viewport
};

CalendarView::Fonts      fonts{};
Object::Context*         context{};
Handle                   root{};
Nodes                    n{};
vector<Page>             pages{}; // the last one is the month shown, the others are sliding out
weekday                  first_day{};
year_month_day           today{};
Timer::EventHandle       midnight{};
float                    scrolled{};
steady_clock::time_point last_turn{};
void (*on_back)(){};

weekday find_first_day() {
#ifdef __GLIBC__
	// Read from an own locale object: the rest of the program stays in the C locale.
	if(const locale_t locale{newlocale(LC_TIME_MASK, "", locale_t{})}) {
		const int first{*nl_langinfo_l(_NL_TIME_FIRST_WEEKDAY, locale)};
		const int origin{static_cast<int>(reinterpret_cast<intptr_t>(nl_langinfo_l(_NL_TIME_WEEK_1STDAY, locale)))};
		freelocale(locale);
		return Month::to_first_weekday(origin, first);
	}
#endif
	return Monday;
}

year_month_day find_today() {
	return year_month_day{floor<days>(current_zone()->to_local(system_clock::now()))};
}

year_month month_of(const year_month_day& date) {
	return date.year() / date.month();
}

float height_of(year_month month) {
	return static_cast<float>(Month::make_grid(month, first_day).weeks_) * k_row;
}

constexpr bool is_weekend(weekday day) {
	return day == Saturday || day == Sunday;
}

Frame cell_of(unsigned index) {
	return {.x_      = static_cast<float>(index % 7) * k_column,
	        .y_      = static_cast<float>(index / 7) * k_row,
	        .width_  = k_column,
	        .height_ = k_row};
}

// A whole month is one mask: a text node per day would cost a texture and a draw call each.
Texture draw_month(float scale, float, float, uintptr_t argument) {
	const year_month  month{year_month{year{0} / January} + months{static_cast<int>(argument)}};
	const Month::Grid grid{Month::make_grid(month, first_day)};
	const auto        to_pixels = [scale](float v) { return static_cast<int>(lround(v * scale)); };
	const int         width{to_pixels(Panel::k_content)};
	const int         height{to_pixels(height_of(month))};
	PageVector<uint8_t> mask(static_cast<size_t>(width) * static_cast<size_t>(height));

	for(unsigned day{1}; day <= grid.days_; ++day) {
		const unsigned      index{grid.leading_ + day - 1};
		const Frame         cell{cell_of(index)};
		const bool          is_today{month / day == today};
		const bool          is_dim{!is_today && is_weekend(first_day + days{index % 7})};
		const FontHandle    font{is_today ? fonts.title_ : fonts.body_};
		const Text::Metrics metrics{Text::get_metrics(font)};
		const Text::Bitmap  ink{Text::draw(format("{}", day), font, scale)};
		const int           ink_width{static_cast<int>(ink.width_)};
		const int           left{to_pixels(cell.x_ + cell.width_ / 2.f - static_cast<float>(ink_width) / scale / 2.f)};
		const int           top{
			to_pixels(cell.y_ + (cell.height_ + metrics.ascender_ - metrics.descender_) / 2.f) + ink.offset_y_};
		for(int y{max(0, -top)}; y < static_cast<int>(ink.height_) && top + y < height; ++y)
			for(int x{max(0, -left)}; x < ink_width && left + x < width; ++x) {
				const auto coverage{static_cast<float>(ink.pixels_[static_cast<size_t>(y) * ink.stride_ + static_cast<size_t>(x)])};
				mask[static_cast<size_t>(top + y) * static_cast<size_t>(width) + static_cast<size_t>(left + x)] =
					static_cast<uint8_t>(is_dim ? coverage * Panel::k_secondary[3] : coverage);
			}
	}

	Texture texture{};
	texture.upload(width, height, Texture::Format::R8, mask);
	texture.set_scale(scale);
	return texture;
}

Page make_page(year_month month, float y) {
	Page page{.month_ = month, .y_ = y, .height_ = height_of(month)};
	page.group_ = context->create_group(n.strip_, {.y_ = y, .width_ = Panel::k_content, .height_ = page.height_});
	if(month == month_of(today)) {
		const Frame cell{
			cell_of(Month::make_grid(month, first_day).leading_ + static_cast<unsigned>(today.day()) - 1)};
		context->create_rect(page.group_,
			Object::RectDesc{
				.frame_  = {.x_      = cell.x_ + (cell.width_ - k_today) / 2.f,
				            .y_      = cell.y_ + (cell.height_ - k_today) / 2.f,
				            .width_  = k_today,
				            .height_ = k_today},
				.color_  = Panel::k_red,
				.radius_ = k_today / 2.f,
			});
	}
	context->text(context->create_text(page.group_, {.color_ = Color::k_white}))
		.set_raster(draw_month, static_cast<uintptr_t>((month - year{0} / January).count()));
	return page;
}

void show_title() {
	context->text(n.title_).set_text(format("{:%B %Y}", pages.back().month_));
}

void fade(Handle page, float to) {
	context->animate(Object::TAnimDesc{
		.h_ = page, .to_ = to, .t_ = Timings::k_smooth, .delay_ = 0.f, .p_ = Prop::Opacity, .on_done_ = {}});
}

void drop_page(size_t i) {
	context->destroy(pages[i].group_);
	pages.erase(pages.begin() + static_cast<ptrdiff_t>(i));
}

// The strip has arrived: only the shown month stays, back at the start.
void on_arrived() {
	while(pages.size() > 1)
		drop_page(0);
	pages.back().y_ = 0.f;
	context->set_pos(pages.back().group_, 0.f, 0.f);
	context->set_pos(n.strip_, 0.f, 0.f);
}

void show_month(year_month month) {
	const Page from{pages.back()};
	if(month == from.month_)
		return;
	const bool  is_later{month > from.month_};
	const float y{is_later ? from.y_ + from.height_ : from.y_ - height_of(month)};

	// Turning back halfway: that month is still there. Anything else on that side is in the way.
	optional<Page> known{};
	for(size_t i{pages.size() - 1}; i-- > 0;) {
		if(is_later ? pages[i].y_ < from.y_ : pages[i].y_ > from.y_)
			continue;
		if(pages[i].month_ == month && pages[i].y_ == y) {
			known = pages[i];
			pages.erase(pages.begin() + static_cast<ptrdiff_t>(i));
		} else {
			drop_page(i);
		}
	}
	while(pages.size() >= k_max_pages)
		drop_page(0);
	if(!known) {
		known = make_page(month, y);
		context->set_opacity(known->group_, 0.f);
	}
	pages.push_back(*known);
	fade(from.group_, 0.f);
	fade(known->group_, 1.f);
	context->animate(Object::SAnimDesc{
		.h_ = n.strip_, .to_ = -y, .s_ = Springs::k_smooth, .delay_ = 0.f, .p_ = Prop::Y, .on_done_ = on_arrived});
	show_title();
	StateManager::refresh_size();
}

void turn(int by) {
	show_month(pages.back().month_ + months{by});
}

void on_scroll(const Object::Event& e) {
	const auto now{steady_clock::now()};
	if(now - last_turn < k_scroll_pause)
		return;
	scrolled = scrolled * e.dy_ < 0.f ? e.dy_ : scrolled + e.dy_;
	if(abs(scrolled) < k_scroll_step)
		return;
	turn(scrolled > 0.f ? 1 : -1);
	scrolled  = 0.f;
	last_turn = now;
}

bool on_key(const Object::KeyEvent& e) {
	switch(e.keysym_) {
		case XKB_KEY_Left:
		case XKB_KEY_Up:
		case XKB_KEY_Page_Up:
			turn(-1);
			return true;
		case XKB_KEY_Right:
		case XKB_KEY_Down:
		case XKB_KEY_Page_Down:
			turn(1);
			return true;
		case XKB_KEY_Home:
			show_month(month_of(today));
			return true;
		default:
			return false;
	}
}

void wait_for_midnight();

void on_midnight() {
	midnight = {};
	const year_month_day before{today};
	today = find_today();
	if(today != before) {
		for(Page& page : pages) {
			if(page.month_ != month_of(before) && page.month_ != month_of(today))
				continue;
			const float opacity{context->get_prop(page.group_, Prop::Opacity).value_or(1.f)};
			context->destroy(page.group_);
			page = make_page(page.month_, page.y_);
			context->set_opacity(page.group_, opacity);
		}
		// Someone looking at the present stays in the present.
		if(pages.back().month_ == month_of(before))
			show_month(month_of(today));
		fade(pages.back().group_, 1.f);
		Island::request_redraw(true);
	}
	wait_for_midnight();
}

void wait_for_midnight() {
	const auto next{current_zone()->to_sys(local_days{today} + days{1}, choose::earliest)};
	midnight = Api::push_event(ceil<microseconds>(next - system_clock::now()), on_midnight, 0.f);
}

void build_header() {
	const Handle header{Panel::make_box(*context,
		n.content_,
		{.spacing_ = Panel::k_gap_small, .align_ = Object::Alignment::Center})};
	context->set_size_mode(header, Object::Axis::Horizontal, Object::SizeMode::Grow);

	Panel::make_back(*context, header, [](const Object::Event&) { on_back(); });

	const Handle middle{Panel::make_box(*context, header, {})};
	context->set_size_mode(middle, Object::Axis::Horizontal, Object::SizeMode::Grow);
	const Handle title{Panel::make_button(*context,
		middle,
		{.height_ = k_title_height},
		k_title_height / 2.f,
		Panel::Style::Plain,
		[](const Object::Event&) { show_month(month_of(today)); })};
	context->set_layout(title,
		{.padding_ = Object::Insets::xy(k_title_padding, 0.f), .align_ = Object::Alignment::Center});
	context->set_size_mode(title, Object::Axis::Horizontal, Object::SizeMode::Fit);
	n.title_ = Widgets::make_text(*context, title, fonts.title_, Color::k_white);

	// Up and down, the way the months move; left and right would look like a second back button.
	const Handle earlier{Panel::make_round_button(*context, header, "chevron_down", k_chevron, [](const Object::Event&) { turn(-1); })};
	for(const Handle icon : context->children(earlier))
		context->image(icon).set_uv({.u0_ = 0.f, .v0_ = 1.f, .u1_ = 1.f, .v1_ = 0.f});
	Panel::make_round_button(*context, header, "chevron_down", k_chevron, [](const Object::Event&) { turn(1); });
}

void build_weekdays() {
	const Handle row{context->create_group(n.content_, {.width_ = Panel::k_content, .height_ = k_weekdays})};
	context->set_layout(row, {});
	for(unsigned column{}; column < 7; ++column) {
		const Handle cell{context->create_group(row, {.width_ = k_column, .height_ = k_weekdays})};
		context->set_layout(cell, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
		context->text(Widgets::make_text(*context, cell, fonts.caption_, Panel::k_secondary))
			.set_text(format("{:%a}", first_day + days{column}).substr(0, 1));
	}
}

}

namespace CalendarView {

float get_height() {
	const float month{pages.empty() ? 0.f : pages.back().height_};
	return Panel::k_padding + Panel::k_button + k_weekdays + month + Panel::k_padding;
}

void start(Object::Context& ctx, Handle page, const Fonts& arg_fonts, void (*arg_on_back)()) {
	context   = &ctx;
	root      = page;
	fonts     = arg_fonts;
	on_back   = arg_on_back;
	first_day = find_first_day();
	today     = find_today();

	n.content_ = ctx.create_group(page);
	ctx.set_layout(page, {});
	ctx.set_layout(n.content_,
		{.padding_ = {.left_ = Panel::k_padding, .top_ = Panel::k_padding, .right_ = Panel::k_padding},
		 .dir_     = Object::Direction::Column});
	ctx.set_size_mode(n.content_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	ctx.set_size_mode(n.content_, Object::Axis::Vertical, Object::SizeMode::Grow);
	ctx.on_key(n.content_, on_key);
	ctx.set_focus(n.content_);

	build_header();
	build_weekdays();
	n.viewport_ = ctx.create_group(n.content_);
	ctx.set_size_mode(n.viewport_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	ctx.set_size_mode(n.viewport_, Object::Axis::Vertical, Object::SizeMode::Grow);
	ctx.set_clip(n.viewport_, true);
	ctx.set_clickable(n.viewport_, true); // a click on a day must not reach the island and close the page
	ctx.on(n.viewport_, Object::EventType::Scroll, on_scroll);
	n.strip_ = ctx.create_group(n.viewport_, {.width_ = Panel::k_content, .height_ = 0.f});

	pages.push_back(make_page(month_of(today), 0.f));
	show_title();
	wait_for_midnight();
}

void stop() {
	if(!n.content_)
		return;
	Api::cancel_event(midnight);
	midnight = {};
	scrolled = 0.f;
	context->destroy(n.content_);
	context->clear_layout(root);
	n = {};
	pages.clear();
}

}
