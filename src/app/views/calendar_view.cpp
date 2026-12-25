#include "app/views/calendar_view.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <langinfo.h>
#include <locale.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "app/API.hpp"
#include "app/calendars.hpp"
#include "app/control.hpp"
#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "app/views/day_list.hpp"
#include "app/views/event_editor.hpp"
#include "app/views/mask.hpp"
#include "app/views/month.hpp"
#include "app/views/widgets.hpp"
#include "backend/timer.hpp"
#include "graphics/texture.hpp"
#include "scene/animation.hpp"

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
constexpr float k_top{Panel::k_padding + Panel::k_button + k_weekdays}; // where the month begins

constexpr float  k_dot{4.f};
constexpr float  k_dot_gap{2.5f};
constexpr float  k_dot_offset{12.f}; // below the middle of a day; inside the red circle too
constexpr size_t k_max_dots{3};

constexpr float k_list_gap{8.f};
constexpr float k_max_height{480.f}; // what the surface has room for below the largest gap and above a timer's alert
constexpr float k_max_list{184.f};   // a bit more than four events, so that a fifth one shows there is more
constexpr float k_footer{28.f};
constexpr float k_footer_end{8.f}; // its text has air around it already
constexpr float k_cross{12.f};

constexpr float  k_scroll_step{15.f}; // one notch of a wheel
constexpr auto   k_scroll_pause{160ms}; // a touchpad swipe turns pages one by one, not all at once
constexpr size_t k_max_pages{4};

/// @brief Which calendars have something on each day of a month, k_no_dot where there is nothing more.
using Dots = array<array<uint8_t, k_max_dots>, 31>;
constexpr uint8_t k_no_dot{0xFF};
constexpr size_t  k_calendars{Calendars::k_own + 1};

struct Page {
	year_month                         month_{};
	Handle                             group_{};
	float                              y_{}; // place on the strip
	float                              height_{};
	Handle                             marker_{}; // circle behind the selected day
	Handle                             dots_{};
	shared_ptr<const Calendars::Month> events_{};
};

struct Nodes {
	Handle content_{};
	Handle title_{};
	Handle viewport_{};
	Handle strip_{}; // months under each other; it slides behind the viewport
	Handle below_{}; // the selected day, right under the month
	Handle footer_{};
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
map<uintptr_t, Dots> dots{}; // of the months in `pages`, for drawing
optional<local_days> selected{};
bool            wants_today{}; // nobody has touched the page yet: today is selected once it is known to have events
Calendars::Note note{};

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

uintptr_t to_index(year_month month) {
	return static_cast<uintptr_t>((month - year{0} / January).count());
}

// A whole month is one mask: a text node per day would cost a texture and a draw call each.
Texture draw_month(float scale, float, float, uintptr_t argument) {
	const year_month  month{year_month{year{0} / January} + months{static_cast<int>(argument)}};
	const Month::Grid grid{Month::make_grid(month, first_day)};
	Mask              mask{Panel::k_content, height_of(month), scale};
	for(unsigned day{1}; day <= grid.days_; ++day) {
		const unsigned index{grid.leading_ + day - 1};
		const Frame    cell{cell_of(index)};
		const bool     is_today{month / day == today};
		const bool     is_dim{!is_today && is_weekend(first_day + days{index % 7})};
		mask.draw_text(format("{}", day),
			is_today ? fonts.title_ : fonts.body_,
			cell.x_ + cell.width_ / 2.f,
			cell.y_ + cell.height_ / 2.f,
			Mask::Anchor::Center,
			is_dim ? Panel::k_secondary[3] : 1.f);
	}
	return mask.finish();
}

// The dots of one calendar in one month: a texture for each color, whatever the number of days.
Texture draw_dots(float scale, float, float, uintptr_t argument) {
	const uintptr_t   index{argument / k_calendars};
	const auto        calendar{static_cast<uint8_t>(argument % k_calendars)};
	const year_month  month{year_month{year{0} / January} + months{static_cast<int>(index)}};
	const Month::Grid grid{Month::make_grid(month, first_day)};
	Mask              mask{Panel::k_content, height_of(month), scale};
	const auto        it{dots.find(index)};
	if(it == dots.end())
		return mask.finish();
	for(unsigned day{1}; day <= grid.days_; ++day) {
		if(month / day == today)
			continue; // those are white, on the red circle
		const auto& row{it->second[day - 1]};
		const auto  count{static_cast<float>(ranges::count_if(row, [](uint8_t dot) { return dot != k_no_dot; }))};
		const Frame cell{cell_of(grid.leading_ + day - 1)};
		for(size_t i{}; i < row.size(); ++i)
			if(row[i] == calendar)
				mask.draw_dot(cell.x_ + cell.width_ / 2.f +
						(static_cast<float>(i) - (count - 1.f) / 2.f) * (k_dot + k_dot_gap),
					cell.y_ + cell.height_ / 2.f + k_dot_offset,
					k_dot / 2.f);
	}
	return mask.finish();
}

Dots find_dots(year_month month, const Calendars::Month& events) {
	Dots out{};
	for(auto& row : out)
		row.fill(k_no_dot);
	const local_days first{month / 1}, last{month / chrono::last};
	for(const Calendars::Entry& entry : events.entries_)
		for(local_days day{max(entry.first_day_, first)}; day <= min(entry.last_day_, last); day += days{1}) {
			auto& row{out[static_cast<size_t>((day - first).count())]};
			for(uint8_t& dot : row)
				if(dot == entry.calendar_ || dot == k_no_dot) {
					dot = entry.calendar_;
					break;
				}
		}
	// Always in the order of the list in the settings, not in that of the events.
	for(auto& row : out)
		ranges::sort(row);
	return out;
}

void select_day(optional<local_days> day);

void on_day_click(const Object::Event& e) {
	const local_days day{pages.back().month_ / chrono::day{e.tag_}};
	select_day(selected == day ? nullopt : optional{day});
}

// Between two circles the nearer day is meant.
void on_month_click(const Object::Event& e) {
	const Page& page{pages.back()};
	const Frame area{context->get_absolute_frame(page.group_)};
	const auto  column{static_cast<int>(floor((e.x_ - area.x_) / k_column))};
	const auto  row{static_cast<int>(floor((e.y_ - area.y_) / k_row))};
	const auto  grid{Month::make_grid(page.month_, first_day)};
	const int   day{row * 7 + column - static_cast<int>(grid.leading_) + 1};
	if(column < 0 || column > 6 || row < 0 || day < 1 || day > static_cast<int>(grid.days_))
		return;
	const local_days date{page.month_ / chrono::day{static_cast<unsigned>(day)}};
	select_day(selected == date ? nullopt : optional{date});
}

Frame circle_of(year_month month, unsigned day) {
	const Frame cell{cell_of(Month::make_grid(month, first_day).leading_ + day - 1)};
	return {.x_  = cell.x_ + (cell.width_ - k_today) / 2.f,
		.y_      = cell.y_ + (cell.height_ - k_today) / 2.f,
		.width_  = k_today,
		.height_ = k_today};
}

Page make_page(year_month month, float y) {
	Page page{.month_ = month, .y_ = y, .height_ = height_of(month)};
	page.group_ = context->create_group(n.strip_, {.y_ = y, .width_ = Panel::k_content, .height_ = page.height_});
	page.marker_ = context->create_rect(page.group_,
		Object::RectDesc{.frame_ = {.width_ = k_today, .height_ = k_today},
			.color_              = Panel::k_fill_hover,
			.radius_             = k_today / 2.f});
	context->set_opacity(page.marker_, 0.f);
	if(month == month_of(today))
		context->create_rect(page.group_,
			Object::RectDesc{
				.frame_  = circle_of(month, static_cast<unsigned>(today.day())),
				.color_  = Panel::k_red,
				.radius_ = k_today / 2.f,
			});
	for(unsigned day{1}; day <= static_cast<unsigned>((month / last).day()); ++day)
		Panel::make_button(*context,
			page.group_,
			circle_of(month, day),
			k_today / 2.f,
			Panel::Style::Plain,
			on_day_click,
			day);
	context->text(context->create_text(page.group_, {.color_ = Panel::k_primary}))
		.set_raster(draw_month, to_index(month));
	return page;
}

/// @brief Puts the dots of a month under its days once its events are known.
void show_dots(Page& page, bool should_animate) {
	auto events{Calendars::get_month(page.month_)};
	if(!events || events == page.events_)
		return;
	const bool is_first{!page.events_};
	page.events_ = std::move(events);
	const uintptr_t index{to_index(page.month_)};
	const Dots&     found{dots[index] = find_dots(page.month_, *page.events_)};
	context->destroy(page.dots_);
	page.dots_ = context->create_group(page.group_, {.width_ = Panel::k_content, .height_ = page.height_});

	map<uint8_t, Color> colors{};
	for(const Calendars::Entry& entry : page.events_->entries_)
		colors.emplace(entry.calendar_, entry.color_);
	for(const auto& [calendar, color] : colors)
		if(ranges::any_of(found, [&](const auto& row) { return ranges::contains(row, calendar); }))
			context->text(context->create_text(page.dots_, {.color_ = color}))
				.set_raster(draw_dots, index * k_calendars + calendar);

	if(page.month_ == month_of(today)) {
		const auto& row{found[static_cast<unsigned>(today.day()) - 1]};
		const auto  count{static_cast<float>(ranges::count_if(row, [](uint8_t dot) { return dot != k_no_dot; }))};
		const Frame circle{circle_of(page.month_, static_cast<unsigned>(today.day()))};
		for(float i{}; i < count; ++i)
			context->create_rect(page.dots_,
				Object::RectDesc{
					.frame_  = {.x_ = circle.x_ + k_today / 2.f + (i - (count - 1.f) / 2.f) * (k_dot + k_dot_gap) -
							k_dot / 2.f,
						.y_      = circle.y_ + k_today / 2.f + k_dot_offset - k_dot / 2.f,
						.width_  = k_dot,
						.height_ = k_dot},
					.color_  = Color::k_white,
					.radius_ = k_dot / 2.f,
				});
	}
	if(should_animate && is_first) {
		context->set_opacity(page.dots_, 0.f);
		context->animate(Object::TAnimDesc{.h_ = page.dots_,
			.to_                               = 1.f,
			.t_                                = Timings::k_quick,
			.delay_                            = 0.f,
			.p_                                = Prop::Opacity,
			.on_done_                          = {}});
	}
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
	dots.erase(to_index(pages[i].month_));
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

float get_footer_height() {
	return n.footer_ ? k_footer : 0.f;
}

float get_list_height() {
	if(EventEditor::is_open())
		return k_list_gap + EventEditor::get_height();
	return DayList::is_shown() ? k_list_gap + DayList::get_height() : 0.f;
}

/// @brief Returns true if there is something between the month and the footer.
bool has_list() {
	return EventEditor::is_open() || DayList::is_shown();
}

/// @brief Moves what depends on the month's and the day's height, with the spring that moves the panel.
void place_below(bool should_animate) {
	const float month{pages.back().height_};
	// Without anything below, a month on its way slides out at the edge of the panel.
	const float view{month + (n.footer_ || has_list() ? 0.f : Panel::k_padding)};
	const bool  is_growing{CalendarView::get_height() > context->get_frame(root).height_};
	const auto  move{[&](Handle h, Prop p, float to) {
		if(!h || context->get_anim_target(h, p).value_or(context->get_prop(h, p).value_or(0.f)) == to)
			return;
		if(should_animate) {
			context->animate(Object::SAnimDesc{.h_ = h,
				.to_                               = to,
				.s_                                = is_growing ? Springs::k_expand : Springs::k_collapse,
				.delay_                            = 0.f,
				.p_                                = p});
		} else {
			context->cancel_animation(h, p);
			context->set_prop(h, p, to);
		}
	}};
	move(n.viewport_, Prop::H, view);
	move(n.below_, Prop::Y, k_top + month);
	move(n.footer_, Prop::Y, get_list_height() + (has_list() ? 0.f : k_list_gap / 2.f));
}

void open_link(string_view link) {
	Control::open_link(link);
	StateManager::switch_state(StateManager::get_resting_state()); // the browser is what the user looks at now
}

void edit(uint64_t id);

void show_day(bool should_animate) {
	if(EventEditor::is_open())
		return;
	const Page& page{pages.back()};
	if(!selected) {
		DayList::hide(should_animate);
		return;
	}
	const float room{
		k_max_height - k_top - page.height_ - k_list_gap - (n.footer_ ? k_footer + k_footer_end : Panel::k_padding)};
	DayList::show(*context,
		n.below_,
		{.fonts_         = {.body_ = fonts.body_, .caption_ = fonts.caption_},
			.month_      = page.events_,
			.day_        = *selected,
			.y_          = k_list_gap,
			.max_height_ = min(room, k_max_list),
			.end_        = n.footer_ ? 0.f : Panel::k_padding,
			.on_link_    = open_link,
			.on_own_     = edit},
		should_animate);
}

/// @brief Slides the circle to the selected day, or lets it appear there.
void place_marker(bool should_animate) {
	const Page& page{pages.back()};
	if(!page.marker_)
		return;
	const bool is_here{selected && month_of(year_month_day{*selected}) == page.month_};
	const bool was_here{context->get_anim_target(page.marker_, Prop::Opacity)
							.value_or(context->get_prop(page.marker_, Prop::Opacity).value_or(0.f)) > 0.f};
	if(is_here) {
		const Frame to{circle_of(page.month_, static_cast<unsigned>(year_month_day{*selected}.day()))};
		for(const auto& [p, v] : {pair{Prop::X, to.x_}, pair{Prop::Y, to.y_}}) {
			if(was_here && should_animate) {
				context->animate(
					Object::SAnimDesc{.h_ = page.marker_, .to_ = v, .s_ = Springs::k_press, .delay_ = 0.f, .p_ = p});
			} else {
				context->cancel_animation(page.marker_, p);
				context->set_prop(page.marker_, p, v);
			}
		}
	}
	if(is_here != was_here)
		context->animate(Object::TAnimDesc{.h_ = page.marker_,
			.to_                               = is_here ? 1.f : 0.f,
			.t_                                = Timings::k_quick,
			.delay_                            = 0.f,
			.p_                                = Prop::Opacity,
			.on_done_                          = {}});
}

void show_month(year_month month);

void select_day(optional<local_days> day) {
	wants_today = false;
	if(EventEditor::is_open()) {
		// The day of the event is chosen in the month, and it has one.
		if(!day)
			return;
		EventEditor::set_day(*day);
	}
	if(day == selected)
		return;
	selected = day;
	if(day && month_of(year_month_day{*day}) != pages.back().month_) {
		show_month(month_of(year_month_day{*day})); // which shows the day as well
		return;
	}
	place_marker(true);
	show_day(true);
	place_below(true);
	StateManager::refresh_size();
}

bool has_events(const Page& page, local_days day) {
	return page.events_ && ranges::any_of(page.events_->entries_, [&](const Calendars::Entry& e) {
		return e.first_day_ <= day && e.last_day_ >= day;
	});
}

void select_today() {
	const local_days day{today};
	if(has_events(pages.back(), day))
		select_day(day);
}

void show_month(year_month month) {
	const Page from{pages.back()};
	if(month == from.month_)
		return;
	wants_today = false;
	// A day of another month cannot stay below this one, but an event being written keeps its day.
	if(selected && !EventEditor::is_open() && month_of(year_month_day{*selected}) != month) {
		selected.reset();
		place_marker(true);
	}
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
	show_dots(pages.back(), false);
	place_marker(false);
	show_day(true);
	place_below(true);
	StateManager::refresh_size();
}

void show_footer();

void on_edited(local_days day) {
	EventEditor::stop();
	context->set_focus(n.content_);
	show_footer();
	selected = nullopt;
	select_day(day);
	show_day(true);
	place_below(true);
	StateManager::refresh_size();
}

/// @brief Opens the editor in place of the list; 0 makes a new event on the selected day.
void edit(uint64_t id) {
	if(EventEditor::is_open())
		return;
	Own::Event event{.start_ = selected.value_or(local_days{month_of(today) == pages.back().month_ ? today : pages.back().month_ / 1})};
	if(id != 0) {
		const auto known{Calendars::get_own(id)};
		if(!known)
			return;
		event = *known;
	}
	const local_days day{floor<days>(event.start_)};
	DayList::hide(true);
	EventEditor::start(*context,
		n.below_,
		{.body_    = fonts.body_,
			.caption_ = fonts.caption_,
			.event_   = std::move(event),
			.x_       = Panel::k_padding,
			.y_       = k_list_gap,
			.width_   = Panel::k_content,
			.on_done_ = on_edited});
	show_footer();
	select_day(day);
	place_marker(true);
	place_below(true);
	StateManager::refresh_size();
	Island::request_redraw(true);
}

void go_to_today() {
	show_month(month_of(today));
	if(!selected)
		select_today();
	else
		select_day(local_days{today});
}

/// @brief Moves the selected day; the first key chooses today, or the first of a month that is not the present one.
void step(int by) {
	const year_month month{pages.back().month_};
	const local_days start{month == month_of(today) ? local_days{today} : local_days{month / 1}};
	select_day(selected ? *selected + days{by} : start);
}

void turn_with_day(int by) {
	const year_month month{pages.back().month_ + months{by}};
	if(!selected) {
		show_month(month);
		return;
	}
	const auto day{year_month_day{*selected}.day()};
	select_day(local_days{month / min(day, (month / last).day())});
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
			step(-1);
			return true;
		case XKB_KEY_Right:
			step(1);
			return true;
		case XKB_KEY_Up:
			step(-7);
			return true;
		case XKB_KEY_Down:
			step(7);
			return true;
		case XKB_KEY_Page_Up:
			turn_with_day(-1);
			return true;
		case XKB_KEY_Page_Down:
			turn_with_day(1);
			return true;
		case XKB_KEY_Home:
			go_to_today();
			return true;
		case XKB_KEY_Return:
		case XKB_KEY_KP_Enter:
			if(const string link{DayList::get_link()}; !link.empty() && !e.is_repeat_)
				open_link(link);
			return true;
		case XKB_KEY_n:
			edit(0);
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
			show_dots(page, false);
			context->set_opacity(page.group_, opacity);
		}
		place_marker(false);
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
		{.spacing_ = Panel::k_gap - k_title_padding, .align_ = Object::Alignment::Center})};
	context->set_size_mode(header, Object::Axis::Horizontal, Object::SizeMode::Grow);

	Panel::make_back(*context, header, [](const Object::Event&) { on_back(); });

	const Handle middle{Panel::make_box(*context, header, {})};
	context->set_size_mode(middle, Object::Axis::Horizontal, Object::SizeMode::Grow);
	const Handle title{Panel::make_button(*context,
		middle,
		{.height_ = k_title_height},
		k_title_height / 2.f,
		Panel::Style::Plain,
		[](const Object::Event&) { go_to_today(); })};
	context->set_layout(title,
		{.padding_ = Object::Insets::xy(k_title_padding, 0.f), .align_ = Object::Alignment::Center});
	context->set_size_mode(title, Object::Axis::Horizontal, Object::SizeMode::Fit);
	n.title_ = Widgets::make_text(*context, title, fonts.title_, Panel::k_primary);

	// Up and down, the way the months move; left and right would look like a second back button.
	const Handle steps{Panel::make_box(*context, header, {.spacing_ = Panel::k_gap_small})};
	Panel::make_round_button(*context, steps, "plus", k_chevron, [](const Object::Event&) { edit(0); });
	const Handle earlier{Panel::make_round_button(*context, steps, "chevron_down", k_chevron, [](const Object::Event&) { turn(-1); })};
	for(const Handle icon : context->children(earlier))
		context->image(icon).set_uv({.u0_ = 0.f, .v0_ = 1.f, .u1_ = 1.f, .v1_ = 0.f});
	Panel::make_round_button(*context, steps, "chevron_down", k_chevron, [](const Object::Event&) { turn(1); });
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

/// @brief Shows or removes the line at the bottom: the offer to connect a calendar, or that one did not load.
void show_footer() {
	const auto next{EventEditor::is_open() ? Calendars::Note{} : Calendars::get_note()}; // no room for both
	const bool is_hint{Calendars::is_hint_wanted() && !EventEditor::is_open()};
	if(next.text_ == note.text_ && static_cast<bool>(n.footer_) == (is_hint || !next.text_.empty()))
		return;
	note = next;
	context->destroy(exchange(n.footer_, {}));
	if(note.text_.empty() && !is_hint)
		return;
	n.footer_ =
		context->create_group(n.below_, {.x_ = Panel::k_padding, .width_ = Panel::k_content, .height_ = k_footer});
	context->set_layout(n.footer_, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	if(!is_hint && !note.is_link_problem_) {
		context->text(Widgets::make_text(*context, n.footer_, fonts.caption_, Panel::k_secondary)).set_text(note.text_);
		return;
	}
	const Handle button{Panel::make_button(*context,
		n.footer_,
		{.height_ = k_footer},
		k_footer / 2.f,
		Panel::Style::Plain,
		[](const Object::Event&) {
			Control::open_settings("calendars");
			StateManager::switch_state(StateManager::get_resting_state());
		})};
	context->set_layout(button,
		{.padding_ = Object::Insets::xy(k_title_padding, 0.f), .spacing_ = 4.f, .align_ = Object::Alignment::Center});
	context->set_size_mode(button, Object::Axis::Horizontal, Object::SizeMode::Fit);
	context->text(Widgets::make_text(*context, button, fonts.caption_, Panel::k_secondary))
		.set_text(is_hint ? "Connect a calendar in Settings" : note.text_);
	Panel::make_icon(*context, button, "chevron", 10.f, Panel::k_tertiary);
	if(!is_hint)
		return;
	const Handle close{Panel::make_button(*context,
		n.footer_,
		{.x_ = Panel::k_content - k_footer, .width_ = k_footer, .height_ = k_footer},
		k_footer / 2.f,
		Panel::Style::Plain,
		[](const Object::Event&) {
			Calendars::dismiss_hint();
			CalendarView::refresh();
		})};
	context->set_floating(close, true); // the offer stays in the middle
	Panel::make_icon(*context, close, "cross", k_cross, Panel::k_tertiary);
}
}

namespace CalendarView {

float get_height() {
	const float month{pages.empty() ? 0.f : pages.back().height_};
	const float footer{!n.footer_
			? Panel::k_padding
			: get_footer_height() + k_footer_end + (has_list() ? 0.f : k_list_gap / 2.f)};
	return k_top + month + get_list_height() + footer;
}

void refresh() {
	if(!n.content_)
		return;
	const auto before{pages.back().events_};
	show_dots(pages.back(), true);
	const bool has_footer{static_cast<bool>(n.footer_)};
	show_footer();
	if(wants_today && has_events(pages.back(), local_days{today})) {
		select_day(local_days{today});
	} else if(selected && (before != pages.back().events_ || has_footer != static_cast<bool>(n.footer_))) {
		show_day(false);
	}
	place_below(true);
	StateManager::refresh_size();
}

void start(Object::Context& ctx, Handle page, const Fonts& arg_fonts, void (*arg_on_back)()) {
	context   = &ctx;
	root      = page;
	fonts     = arg_fonts;
	on_back   = arg_on_back;
	first_day = find_first_day();
	today     = find_today();
	wants_today = true;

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
	n.viewport_ = ctx.create_group(n.content_, {.width_ = Panel::k_content});
	ctx.set_clip(n.viewport_, true);
	ctx.on_click(n.viewport_,
		on_month_click); // also without calendars: a click must not reach the island and close the page
	ctx.on(n.viewport_, Object::EventType::Scroll, on_scroll);
	n.strip_ = ctx.create_group(n.viewport_, {.width_ = Panel::k_content, .height_ = 0.f});
	n.below_ = ctx.create_group(n.content_, {.width_ = Panel::k_width, .height_ = 0.f});
	ctx.set_floating(n.below_, true);

	pages.push_back(make_page(month_of(today), 0.f));
	show_title();
	show_dots(pages.back(), false);
	show_footer();
	if(has_events(pages.back(), local_days{today})) {
		wants_today = false;
		selected    = local_days{today};
		place_marker(false);
		show_day(false);
	}
	place_below(false);
	wait_for_midnight();
	Calendars::refresh();
}

void stop() {
	if(!n.content_)
		return;
	Api::cancel_event(midnight);
	midnight = {};
	scrolled = 0.f;
	EventEditor::stop();
	context->destroy(n.content_);
	context->clear_layout(root);
	DayList::stop();
	Calendars::release_months();
	n    = {};
	note = {};
	selected.reset();
	pages.clear();
	dots.clear();
}

}
