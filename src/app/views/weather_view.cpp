#include "app/views/weather_view.hpp"

#include <chrono>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "app/API.hpp"
#include "app/control.hpp"
#include "app/island.hpp"
#include "app/settings.hpp"
#include "app/state_manager.hpp"
#include "app/views/widgets.hpp"
#include "app/weather.hpp"
#include "backend/timer.hpp"
#include "config/config.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

constexpr float    k_now_height{56.f};
constexpr float    k_now_icon{48.f};
constexpr unsigned k_now_font{44};
constexpr float    k_facts_height{40.f};
constexpr float    k_hour_icon{22.f};
constexpr float    k_hours_height{68.f};
constexpr size_t   k_hours{6};
constexpr float    k_message_height{40.f};
constexpr float    k_button_padding{16.f};
constexpr float    k_max_city{150.f};
constexpr auto     k_tick{60s};

WeatherView::Fonts fonts{};
FontHandle         big_font{};
Object::Context*   context{};
Handle             root{};
Handle             content{};
Timer::EventHandle ticker{};
bool               has_forecast{}; // what the page is built for
void (*on_back)(){};

Handle make_line(const Object::LayoutData& layout, float height) {
	const Handle h{Panel::make_box(*context, content, layout)};
	context->set_size_mode(h, Object::Axis::Horizontal, Object::SizeMode::Grow);
	context->set_size_mode(h, Object::Axis::Vertical, Object::SizeMode::Fixed);
	context->set_size(h, Panel::k_content, height);
	return h;
}

Handle make_text(Handle parent, FontHandle font, const Color& color, string_view text) {
	const Handle h{Widgets::make_text(*context, parent, font, color)};
	context->text(h).set_text(text);
	return h;
}

void make_icon(Handle parent, uint8_t code, bool is_day, float size) {
	const Handle h{Panel::make_image(*context, parent, size)};
	Panel::upload(*context, h, format("weather-icons/{}", OpenMeteo::get_icon(code, is_day)), size);
}

void build_header() {
	const Handle header{make_line({.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween}, Panel::k_button)};
	const Handle left{Panel::make_box(*context, header, {.spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center})};
	Panel::make_back(*context, left, [](const Object::Event&) { on_back(); });
	const string& city{Config::get_config().weather_city};
	make_text(left, fonts.title_, Panel::k_primary, city.empty() ? "Weather" : Widgets::elide(city, fonts.title_, k_max_city));
	make_text(header, fonts.caption_, Panel::k_secondary, Weather::get_note());
}

void build_now(const OpenMeteo::Forecast& forecast, const OpenMeteo::Outlook& outlook) {
	const Handle row{make_line({.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween}, k_now_height)};
	const Handle left{Panel::make_box(*context, row, {.spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center})};
	make_icon(left, forecast.code_, forecast.is_day_, k_now_icon);
	make_text(left, big_font, Panel::k_primary, Weather::format_temperature(forecast.temperature_));

	const Handle right{Panel::make_box(
		*context, row, {.spacing_ = 4.f, .dir_ = Object::Direction::Column, .align_ = Object::Alignment::End})};
	make_text(right, fonts.title_, Panel::k_primary, OpenMeteo::describe(forecast.code_, forecast.is_day_));
	if(outlook.day_)
		make_text(right,
			fonts.body_,
			Panel::k_secondary,
			format("High {}  Low {}",
				Weather::format_temperature(outlook.day_->high_),
				Weather::format_temperature(outlook.day_->low_)));
}

void build_fact(Handle parent, string_view name, string_view value) {
	const Handle box{context->create_rect(parent,
		Object::RectDesc{
			.frame_ = {.width_ = (Panel::k_content - Panel::k_gap_small) / 2.f, .height_ = k_facts_height},
			.color_  = Panel::k_fill,
			.radius_ = k_facts_height / 2.f,
		})};
	context->set_layout(box,
		{.padding_ = Object::Insets::xy(k_button_padding, 0.f),
		 .align_   = Object::Alignment::Center,
		 .justify_ = Object::Justify::SpaceBetween});
	make_text(box, fonts.body_, Panel::k_secondary, name);
	make_text(box, fonts.body_, Panel::k_primary, value);
}

string format_hour(const OpenMeteo::Hour& hour, seconds offset) {
	const auto of_day{floor<hours>((hour.time_ + offset).time_since_epoch()) % days{1}};
	if(Settings::get_settings().is_24h_)
		return format("{:02}:00", of_day.count());
	return format("{} {}", make12(of_day).count(), is_am(of_day) ? "AM" : "PM");
}

void build_hours(const OpenMeteo::Forecast& forecast, const OpenMeteo::Outlook& outlook) {
	const Handle row{make_line({.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center}, k_hours_height)};
	if(outlook.hours_.empty()) {
		make_text(row, fonts.body_, Panel::k_secondary, "The next hours appear once you’re connected.");
		return;
	}
	for(const OpenMeteo::Hour& hour : outlook.hours_) {
		const Handle column{context->create_group(
			row, {.width_ = Panel::k_content / static_cast<float>(k_hours), .height_ = k_hours_height})};
		context->set_layout(column,
			{.spacing_ = 6.f,
			 .dir_     = Object::Direction::Column,
			 .align_   = Object::Alignment::Center,
			 .justify_ = Object::Justify::Center});
		make_text(column, fonts.caption_, Panel::k_secondary, format_hour(hour, forecast.offset_));
		make_icon(column, hour.code_, hour.is_day_, k_hour_icon);
		make_text(column, fonts.body_, Panel::k_primary, Weather::format_temperature(hour.temperature_));
	}
}

void build_message() {
	const Handle row{make_line({.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween}, k_message_height)};
	if(Weather::has_place()) {
		const bool is_loading{Weather::get_note().empty()};
		make_text(row, fonts.body_, Panel::k_secondary,
			is_loading ? "Loading the weather…" : "The weather appears once you’re connected.");
		return;
	}
	make_text(row, fonts.body_, Panel::k_secondary, "Choose your city in Settings.");
	const Handle button{Panel::make_button(*context, row, {.height_ = Panel::k_button}, Panel::k_button / 2.f, Panel::Style::Filled,
		[](const Object::Event&) {
			Control::open_settings("weather");
			StateManager::switch_state(StateManager::get_resting_state());
		})};
	context->set_layout(button,
		{.padding_ = Object::Insets::xy(k_button_padding, 0.f),
		 .align_   = Object::Alignment::Center,
		 .justify_ = Object::Justify::Center});
	context->set_size_mode(button, Object::Axis::Horizontal, Object::SizeMode::Fit);
	make_text(button, fonts.body_, Panel::k_primary, "Settings");
}

void on_tick() {
	ticker = {};
	WeatherView::refresh();
}

void build() {
	if(content)
		context->destroy(content);
	content = context->create_group(root);
	context->set_layout(content,
		{.padding_ = Object::Insets::all(Panel::k_padding),
		 .spacing_ = Panel::k_gap,
		 .dir_     = Object::Direction::Column,
		 .align_   = Object::Alignment::Center});
	context->set_size_mode(content, Object::Axis::Horizontal, Object::SizeMode::Grow);
	context->set_size_mode(content, Object::Axis::Vertical, Object::SizeMode::Grow);

	build_header();
	const OpenMeteo::Forecast* const forecast{Weather::get_forecast()};
	has_forecast = forecast != nullptr;
	if(forecast) {
		const auto outlook{OpenMeteo::get_outlook(*forecast, floor<seconds>(system_clock::now()), k_hours)};
		build_now(*forecast, outlook);
		const Handle facts{make_line({.spacing_ = Panel::k_gap_small}, k_facts_height)};
		build_fact(facts, "Feels like", Weather::format_temperature(forecast->feels_like_));
		build_fact(facts, "Chance of rain", outlook.rain_ ? format("{}%", *outlook.rain_) : string{"--"});
		build_hours(*forecast, outlook);
	} else {
		build_message();
	}
	// The age in the header goes on, only while the page is open.
	Api::cancel_event(ticker);
	ticker = forecast ? Api::push_event(duration_cast<microseconds>(k_tick), on_tick, 0) : Timer::EventHandle{};
}

}

namespace WeatherView {

float get_height() {
	const float body{Weather::get_forecast()
			? k_now_height + k_facts_height + k_hours_height + 2.f * Panel::k_gap
			: k_message_height};
	return 2.f * Panel::k_padding + Panel::k_button + Panel::k_gap + body;
}

void start(Object::Context& ctx, Handle page, const Fonts& arg_fonts, void (*arg_on_back)()) {
	stop();
	context  = &ctx;
	root     = page;
	fonts    = arg_fonts;
	on_back  = arg_on_back;
	if(!big_font.id_) // kept from then on: the page fades out with it
		big_font = Api::load_font("Inter", k_now_font, Text::Weight::Medium);
	ctx.set_layout(page, {});
	Weather::refresh();
	build();
}

void refresh() {
	if(!content)
		return;
	const bool had_forecast{has_forecast};
	build();
	if(has_forecast != had_forecast)
		StateManager::refresh_size();
	Island::request_redraw(true);
}

void stop() {
	if(!content)
		return;
	Api::cancel_event(ticker);
	ticker = {};
	context->destroy(content);
	context->clear_layout(root);
	content = {};
	root    = {};
}

}
