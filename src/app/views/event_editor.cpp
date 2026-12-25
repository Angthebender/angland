#include "app/views/event_editor.hpp"

#include <array>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "app/calendars.hpp"
#include "app/island.hpp"
#include "app/views/panel.hpp"
#include "app/views/text_field.hpp"
#include "app/views/widgets.hpp"
#include "app/settings.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;
using Own::Repeats;

namespace {

constexpr float k_line{32.f};
constexpr float k_repeat_icon{12.f};
constexpr float k_repeat_padding{10.f};
constexpr float k_radius{k_line / 2.f};
constexpr float k_text_room{230.f}; // for the time, beside the longest word of the repeat button

constexpr array<string_view, Own::k_repeats_count> k_labels{"Once", "Daily", "Weekly", "Monthly", "Yearly"};

Object::Context*  context{};
EventEditor::Desc desc{};
Handle            group{};
Handle            when{};
Handle            repeats{};
Handle            remove_label{};
TextField         field{};

bool is_24h() {
	return Settings::get_settings().is_24h_;
}

local_days get_day() {
	return floor<days>(desc.event_.start_);
}

/// @brief Reads the line; the number, the day and the repeating are not in it.
Own::Event read() {
	Own::Event out{Own::read_line(field.get_text(), get_day(), is_24h())};
	out.id_      = desc.event_.id_;
	out.repeats_ = desc.event_.repeats_;
	return out;
}

/// @brief Says what the line was understood as, so that nobody has to guess.
void refresh() {
	const Own::Event event{read()};
	string           text{format("{:%a, %b} {} · ", get_day(), static_cast<unsigned>(year_month_day{get_day()}.day()))};
	text += event.is_all_day_
		? string{"All day"}
		: format("{} to {}", Widgets::format_time(event.start_), Widgets::format_time(event.start_ + event.duration_));
	context->text(when).set_text(Widgets::elide(text, desc.caption_, k_text_room));
	context->text(repeats).set_text(k_labels[to_underlying(event.repeats_)]);
	if(remove_label)
		context->text(remove_label).set_text(event.repeats_ == Repeats::Never ? "Delete" : "Delete All");
}

void finish() {
	desc.on_done_(get_day());
	Island::request_redraw(true);
}

void save() {
	Own::Event event{read()};
	if(event.title_.empty() && event.is_all_day_)
		return; // nothing was written yet
	if(event.title_.empty())
		event.title_ = "New Event";
	Calendars::save_own(std::move(event));
	finish();
}

void on_repeat(const Object::Event&) {
	desc.event_.repeats_ = static_cast<Repeats>((to_underlying(desc.event_.repeats_) + 1) % Own::k_repeats_count);
	refresh();
	Island::request_redraw(true);
}

Handle make_text_button(Handle parent, string_view label, const Color& color, float width, Object::EventCallback on_click) {
	const Handle button{
		Panel::make_button(*context, parent, {.width_ = width, .height_ = k_line}, k_radius, Panel::Style::Filled, on_click)};
	const Handle text{Widgets::make_text(*context, button, desc.caption_, color)};
	context->text(text).set_text(label);
	return text;
}

}

namespace EventEditor {

void start(Object::Context& ctx, Handle parent, const Desc& arg_desc) {
	stop();
	context = &ctx;
	desc    = arg_desc;
	group   = ctx.create_group(parent, {.x_ = desc.x_, .y_ = desc.y_, .width_ = desc.width_, .height_ = get_height()});
	ctx.set_layout(group, {.spacing_ = Panel::k_gap_small, .dir_ = Object::Direction::Column});

	const string text{desc.event_.id_ == 0 ? string{} : Own::write_line(desc.event_, is_24h())};
	field.start(ctx,
		group,
		{
			.font_        = desc.body_,
			.placeholder_ = is_24h() ? "Event and time: Lunch 13:00" : "Event and time: Lunch 1pm",
			.text_        = text,
			.width_       = desc.width_,
			.max_length_  = Own::k_max_title,
			.on_submit_   = [](string_view) { save(); },
			.on_change_   = refresh,
			.on_cancel_   = finish,
		});

	const Handle info{ctx.create_group(group, {.width_ = desc.width_, .height_ = k_line})};
	ctx.set_layout(info, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween});
	when = Widgets::make_text(ctx, info, desc.caption_, Panel::k_secondary);
	const Handle chip{Panel::make_button(ctx, info, {.height_ = k_line}, k_radius, Panel::Style::Filled, on_repeat)};
	ctx.set_layout(chip,
		{.padding_ = Object::Insets::xy(k_repeat_padding, 0.f), .spacing_ = 6.f, .align_ = Object::Alignment::Center});
	ctx.set_size_mode(chip, Object::Axis::Horizontal, Object::SizeMode::Fit);
	Panel::make_icon(ctx, chip, "again", k_repeat_icon, Panel::k_secondary);
	repeats = Widgets::make_text(ctx, chip, desc.caption_, Panel::k_primary);

	const Handle row{ctx.create_group(group, {.width_ = desc.width_, .height_ = k_line})};
	ctx.set_layout(row, {.spacing_ = Panel::k_gap_small});
	const bool  is_new{desc.event_.id_ == 0};
	const float count{is_new ? 2.f : 3.f};
	const float width{(desc.width_ - (count - 1.f) * Panel::k_gap_small) / count};
	if(!is_new)
		remove_label = make_text_button(row, "Delete", Panel::k_red, width, [](const Object::Event&) {
			Calendars::remove_own(desc.event_.id_);
			finish();
		});
	make_text_button(row, "Cancel", Panel::k_primary, width, [](const Object::Event&) { finish(); });
	make_text_button(row, is_new ? "Add" : "Save", Panel::k_accent, width, [](const Object::Event&) { save(); });
	refresh();
}

void stop() {
	if(!group)
		return;
	field.stop();
	context->destroy(group);
	group = when = repeats = remove_label = {};
	desc                                  = {};
}

void set_day(local_days day) {
	desc.event_.start_ += day - get_day();
	refresh();
}

bool is_open() {
	return static_cast<bool>(group);
}

float get_height() {
	return TextField::k_height + 2.f * (Panel::k_gap_small + k_line);
}

}
