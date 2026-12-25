#include "app/views/day_list.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <string_view>
#include <utility>
#include <vector>

#include "app/island.hpp"
#include "app/views/mask.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"
#include "graphics/text.hpp"
#include "scene/animation.hpp"
#include "utils/memory.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

constexpr float k_row{40.f};
constexpr float k_row_radius{12.f};
constexpr float k_inset{8.f}; // how far the highlight of a row reaches beyond its content
constexpr float k_row_width{Panel::k_content + 2.f * k_inset};
constexpr float k_bar_width{4.f};
constexpr float k_bar_height{28.f};
constexpr float k_bar_gap{10.f};
constexpr float k_time_gap{12.f};
constexpr float k_line_offset{8.f}; // of the two lines from the middle of a row

/// @brief What a row says, cut to its width.
struct Row {
	Handle box_{}; // empty while it is out of sight
	string title_{};
	string place_{};
	string time_{};
	string until_{};
};

Object::Context*                context{};
DayList::Desc                   desc{};
Handle                          group{};
Handle                          viewport{};
Handle                          strip{};
vector<const Calendars::Entry*> entries{};
vector<Row>                     rows{};
float                           scroll_y{};

float get_width(string_view text, FontHandle font) {
	return text.empty() ? 0.f : Text::draw(text, font).advance_x_;
}

Texture draw_row(float scale, float, float, uintptr_t index) {
	Mask mask{Panel::k_content, k_row, scale};
	// A scale change may come while the rows of the last day still fade out.
	if(index < rows.size()) {
		const Row&  row{rows[index]};
		const float text{k_bar_width + k_bar_gap};
		// The first line has the same place in every row that has two, so times and titles line up.
		const float middle{row.place_.empty() && row.until_.empty() ? k_row / 2.f : k_row / 2.f - k_line_offset};
		const float second{k_row / 2.f + k_line_offset};
		mask.draw_text(row.title_, desc.fonts_.body_, text, middle, Mask::Anchor::Left);
		mask.draw_text(row.place_, desc.fonts_.caption_, text, second, Mask::Anchor::Left, Panel::k_secondary[3]);
		mask.draw_text(row.time_, desc.fonts_.body_, Panel::k_content, middle, Mask::Anchor::Right);
		mask.draw_text(row.until_,
			desc.fonts_.caption_,
			Panel::k_content,
			second,
			Mask::Anchor::Right,
			Panel::k_secondary[3]);
	}
	return mask.finish();
}

void write_times(const Calendars::Entry& entry, Row& row) {
	const local_days day{desc.day_};
	const bool       is_first{entry.first_day_ == day}, is_last{entry.last_day_ == day};
	const auto       name_last_day{[&] {
		return entry.last_day_ - day < days{7}
			? format("to {:%a}", entry.last_day_)
			: format("to {:%b} {}", entry.last_day_, static_cast<unsigned>(year_month_day{entry.last_day_}.day()));
	}};
	if(entry.is_all_day_ || (!is_first && !is_last)) {
		row.time_  = "All-day";
		row.until_ = is_last ? string{} : name_last_day();
	} else if(is_first) {
		row.time_  = Widgets::format_time(entry.start_);
		row.until_ = !is_last           ? name_last_day()
			: entry.end_ > entry.start_ ? Widgets::format_time(entry.end_)
										: string{};
	} else {
		row.time_ = "to " + Widgets::format_time(entry.end_);
	}
}

void write(const Calendars::Entry& entry, Row& row) {
	write_times(entry, row);
	const auto& [body, caption]{desc.fonts_};
	const float time{max(get_width(row.time_, body), get_width(row.until_, caption))};
	const float room{Panel::k_content - k_bar_width - k_bar_gap - k_time_gap - time};
	string      place{entry.location_};
	if(const string_view service{Ics::get_service(entry.link_)}; !service.empty() && !place.contains(service))
		place = place.empty() ? string{service} : format("{} · {}", place, service);
	row.title_ = Widgets::elide(entry.title_, body, room);
	row.place_ = Widgets::elide(place, caption, room);
}

void on_row_click(const Object::Event& e) {
	if(e.tag_ >= entries.size())
		return;
	const Calendars::Entry& entry{*entries[e.tag_]};
	if(entry.own_id_ != 0)
		desc.on_own_(entry.own_id_);
	else
		desc.on_link_(entry.link_);
}

void make_row(size_t index) {
	const Calendars::Entry& entry{*entries[index]};
	Row&                    row{rows[index]};
	const Frame             frame{.y_ = static_cast<float>(index) * k_row, .width_ = k_row_width, .height_ = k_row};
	write(entry, row);
	// Only what leads somewhere lights up under the pointer.
	row.box_ = entry.link_.empty() && entry.own_id_ == 0 ? context->create_group(strip, frame)
								   : Panel::make_button(*context,
										 strip,
										 frame,
										 k_row_radius,
										 Panel::Style::Plain,
										 on_row_click,
										 static_cast<uint32_t>(index));
	context->clear_layout(row.box_);
	context->create_rect(row.box_,
		Object::RectDesc{
			.frame_ =
				{.x_ = k_inset, .y_ = (k_row - k_bar_height) / 2.f, .width_ = k_bar_width, .height_ = k_bar_height},
			.color_  = entry.color_,
			.radius_ = k_bar_width / 2.f,
		});
	const Handle text{context->create_text(row.box_, {.frame_ = {.x_ = k_inset}, .color_ = Panel::k_primary})};
	context->text(text).set_raster(draw_row, index);
}

float get_content_height() {
	return static_cast<float>(max<size_t>(entries.size(), 1)) * k_row;
}

/// @brief Moves the rows and keeps only those that can be seen: a day may have any number of them.
void place_rows() {
	const float visible{DayList::get_height() + desc.end_};
	scroll_y = clamp(scroll_y, 0.f, max(0.f, get_content_height() - DayList::get_height()));
	context->set_pos(strip, 0.f, -scroll_y);
	for(size_t i{}; i < rows.size(); ++i) {
		const float top{static_cast<float>(i) * k_row - scroll_y};
		const bool  is_visible{top + k_row > 0.f && top < visible};
		if(is_visible && !rows[i].box_)
			make_row(i);
		else if(!is_visible && rows[i].box_)
			context->destroy(exchange(rows[i].box_, {}));
	}
}

}

namespace DayList {

void hide(bool should_animate) {
	if(!group)
		return;
	const Handle old{exchange(group, {})};
	if(should_animate) {
		context->set_clickable(viewport, false);
		context->animate(Object::TAnimDesc{
			.h_       = old,
			.to_      = 0.f,
			.t_       = Timings::k_content_out,
			.delay_   = 0.f,
			.p_       = Prop::Opacity,
			.on_done_ = [ctx = context, old] { ctx->destroy(old); },
		});
	} else {
		context->destroy(old);
	}
	stop();
}

void stop() {
	group    = {};
	viewport = {};
	strip    = {};
	scroll_y = 0.f;
	Utils::release(entries);
	Utils::release(rows);
	desc = {};
}

void show(Object::Context& ctx, Handle parent, const Desc& arg_desc, bool should_animate) {
	context = &ctx;
	// The same day with fresh events stays where it was scrolled to.
	const float kept{group && desc.day_ == arg_desc.day_ ? scroll_y : 0.f};
	hide(should_animate);
	desc     = arg_desc;
	scroll_y = kept;
	if(desc.month_)
		for(const Calendars::Entry& entry : desc.month_->entries_)
			if(entry.first_day_ <= desc.day_ && entry.last_day_ >= desc.day_)
				entries.push_back(&entry);
	rows.resize(entries.size());

	// A list that scrolls ends between the two lines of a row: no text is cut, and one sees that there is more.
	if(get_content_height() > desc.max_height_)
		desc.max_height_ = (floor((desc.max_height_ + desc.end_) / k_row - .5f) + .5f) * k_row - desc.end_;

	group    = ctx.create_group(parent, {.y_ = desc.y_, .width_ = Panel::k_width, .height_ = 0.f});
	viewport = ctx.create_group(group,
		{.x_ = Panel::k_padding - k_inset, .width_ = k_row_width, .height_ = get_height() + desc.end_});
	ctx.set_clip(viewport, true);
	ctx.set_clickable(viewport, true); // beside the rows a click does nothing, rather than close the page
	ctx.on(viewport, Object::EventType::Scroll, [](const Object::Event& e) {
		scroll(e.dy_);
		Island::request_redraw(true);
	});
	strip = ctx.create_group(viewport, {.width_ = k_row_width, .height_ = 0.f});
	if(entries.empty()) {
		const Handle box{ctx.create_group(strip, {.width_ = k_row_width, .height_ = k_row})};
		ctx.set_layout(box, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
		ctx.text(Widgets::make_text(ctx, box, desc.fonts_.body_, Panel::k_secondary))
			.set_text(!desc.month_ || Calendars::is_waiting() ? "Loading…" : "No Events");
	}
	place_rows();
	if(should_animate) {
		ctx.set_opacity(group, 0.f);
		ctx.animate(Object::TAnimDesc{.h_ = group,
			.to_                          = 1.f,
			.t_                           = Timings::k_content_in,
			.delay_                       = Timings::k_content_in_delay,
			.p_                           = Prop::Opacity});
	}
}

bool is_shown() {
	return static_cast<bool>(group);
}

float get_height() {
	return group ? min(get_content_height(), desc.max_height_) : 0.f;
}

string get_link() {
	const auto now{current_zone()->to_local(system_clock::now())};
	const auto has_link{[](const Calendars::Entry* e) { return !e->link_.empty(); }};
	const auto next{ranges::find_if(entries,
		[&](const Calendars::Entry* e) { return has_link(e) && !e->is_all_day_ && e->end_ > now; })};
	const auto it{next != entries.end() ? next : ranges::find_if(entries, has_link)};
	return it == entries.end() ? string{} : string{(*it)->link_};
}

void scroll(float dy) {
	if(!group)
		return;
	scroll_y += dy;
	place_rows();
}

}
