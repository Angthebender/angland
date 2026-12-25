#include "app/views/weather_view.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/settings.hpp"
#include "app/state_manager.hpp"
#include "app/views/row_list.hpp"
#include "app/views/text_field.hpp"
#include "app/views/widgets.hpp"
#include "app/weather.hpp"
#include "backend/timer.hpp"
#include "config/config.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

constexpr float    k_now_height{52.f};
constexpr float    k_now_icon{48.f};
constexpr unsigned k_now_font{44};
constexpr float    k_hour_icon{22.f};
constexpr float    k_hours_height{68.f};
constexpr size_t   k_hours{6};
constexpr size_t   k_days{7};
constexpr float    k_day_height{28.f};
constexpr float    k_day_icon{20.f};
constexpr float    k_day_icon_x{88.f};   // left edges and middles, from the left end of the content
constexpr float    k_rain_x{114.f};
constexpr float    k_low_end{192.f};
constexpr float    k_range_x{202.f};
constexpr float    k_range_width{94.f};
constexpr float    k_range_height{4.f};
constexpr float    k_now_dot{6.f};
constexpr uint8_t  k_rain_worth_saying{20};
constexpr float    k_line_height{1.f};
constexpr float    k_message_height{40.f};
constexpr float    k_button_padding{16.f};
constexpr float    k_max_city{150.f};
constexpr float    k_title_height{32.f};
constexpr float    k_title_padding{10.f};
constexpr float    k_field_width{Panel::k_content - Panel::k_button - Panel::k_gap};
constexpr auto     k_tick{60s};
constexpr Color    k_rain_color{"#64D2FF"};

WeatherView::Fonts fonts{};
FontHandle         big_font{};
Object::Context*   context{};
Handle             root{};
Handle             content{};
Handle             message{}; // under the field, while there are no cities to show
Timer::EventHandle ticker{};
float              built_height{}; // what the page is built for
void (*on_back)(){};

// The other face of the page, to choose the city.
enum class Search : uint8_t {
	Idle,
	Running,
	Done,
	Failed,
};

bool                    is_searching{};
Search                  search{};
TextField               field{};
RowList                 list{};
vector<OpenMeteo::City> cities{};
string                  chosen{}; // until the settings are read again

void open_search();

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
	const Handle left{Panel::make_box(*context, header, {.spacing_ = Panel::k_gap - k_title_padding, .align_ = Object::Alignment::Center})};
	Panel::make_back(*context, left, [](const Object::Event&) { on_back(); });
	const string& city{Config::get_config().weather_city};
	const Handle  title{Panel::make_button(*context, left, {.height_ = k_title_height}, k_title_height / 2.f, Panel::Style::Plain,
		 [](const Object::Event&) { open_search(); })};
	context->set_layout(title,
		{.padding_ = Object::Insets::xy(k_title_padding, 0.f), .spacing_ = 6.f, .align_ = Object::Alignment::Center});
	context->set_size_mode(title, Object::Axis::Horizontal, Object::SizeMode::Fit);
	make_text(title, fonts.title_, Panel::k_primary, city.empty() ? "Weather" : Widgets::elide(city, fonts.title_, k_max_city));
	if(!city.empty())
		Panel::make_icon(*context, title, "chevron_down", Panel::k_chevron, Panel::k_secondary);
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
	string facts{format("Feels like {}", Weather::format_temperature(forecast.feels_like_))};
	if(outlook.rain_)
		facts += format("  ·  Rain {}%", *outlook.rain_);
	make_text(right, fonts.body_, Panel::k_secondary, facts);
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

// Cold to hot, in °C; a day's line runs from the color of its low to that of its high.
Color color_of(float celsius) {
	struct Stop {
		float celsius_{};
		Color color_{};
	};
	static constexpr array k_stops{
		Stop{-12.f, Color{"#5E8BFF"}},
		Stop{4.f, Color{"#64D2FF"}},
		Stop{16.f, Color{"#6FDC8C"}},
		Stop{24.f, Color{"#FFD60A"}},
		Stop{32.f, Color{"#FF9F0A"}},
		Stop{40.f, Color{"#FF453A"}},
	};
	const auto* const next{ranges::upper_bound(k_stops, celsius, {}, &Stop::celsius_)};
	if(next == k_stops.begin())
		return next->color_;
	if(next == k_stops.end())
		return prev(next)->color_;
	const Stop& from{*prev(next)};
	const float share{(celsius - from.celsius_) / (next->celsius_ - from.celsius_)};
	Color       out{from.color_};
	for(size_t i{}; i < 4; ++i)
		out[i] = lerp(from.color_[i], next->color_[i], share);
	return out;
}

/// @brief Puts a text beside the middle line of a row, its left or its right end at `x`.
void put_text(Handle row, FontHandle font, const Color& color, string_view text, float x, bool is_right_aligned) {
	const Handle       h{make_text(row, font, color, text)};
	const Widgets::Ink ink{Widgets::get_ink(font, "0")};
	context->set_pos(h,
		is_right_aligned ? x - context->text(h).get_texture_width() : x,
		round((k_day_height - ink.bottom_ - ink.top_) / 2.f));
}

void build_range(Handle row, const OpenMeteo::Day& day, float lowest, float highest, optional<float> now) {
	const float y{(k_day_height - k_range_height) / 2.f};
	context->create_rect(row,
		{.frame_ = {k_range_x, y, k_range_width, k_range_height}, .color_ = Panel::k_fill, .radius_ = k_range_height / 2.f});
	const auto  x_of{[&](float celsius) {
		return k_range_x + k_range_width * (celsius - lowest) / max(highest - lowest, 1.f);
	}};
	const float from{x_of(day.low_)};
	const float width{max(x_of(day.high_) - from, k_range_height)};
	const Handle line{context->create_image(row,
		{.frame_ = {from, y, width, k_range_height}, .radius_ = k_range_height / 2.f})};
	static constexpr array<uint8_t, 1> k_solid{255};
	context->image(line)
		.set_pixels(1, 1, Texture::Format::R8, k_solid)
		.set_gradient({.from_ = color_of(day.low_), .to_ = color_of(day.high_)});
	context->set_size_mode(line, Object::Axis::Horizontal, Object::SizeMode::Fixed);
	context->set_size_mode(line, Object::Axis::Vertical, Object::SizeMode::Fixed);
	context->set_size(line, width, k_range_height);
	if(now)
		context->create_rect(row,
			{.frame_  = {clamp(x_of(*now), from, from + width) - k_now_dot / 2.f, (k_day_height - k_now_dot) / 2.f, k_now_dot, k_now_dot},
			 .color_  = Color::k_white,
			 .radius_ = k_now_dot / 2.f});
}

void build_week(const OpenMeteo::Forecast& forecast, span<const OpenMeteo::Day> week) {
	if(week.empty())
		return;
	const float lowest{ranges::min(week, {}, &OpenMeteo::Day::low_).low_};
	const float highest{ranges::max(week, {}, &OpenMeteo::Day::high_).high_};
	const Handle list{make_line({}, static_cast<float>(week.size()) * k_day_height)};
	context->clear_layout(list);
	for(size_t i{}; i < week.size(); ++i) {
		const OpenMeteo::Day& day{week[i]};
		const Handle row{context->create_group(list,
			{.y_ = static_cast<float>(i) * k_day_height, .width_ = Panel::k_content, .height_ = k_day_height})};
		const string name{i == 0 ? "Today" : i == 1 ? "Tomorrow" : format("{:%A}", floor<days>(day.start_ + forecast.offset_ + 12h))};
		put_text(row, fonts.body_, Panel::k_primary, name, 0.f, false);
		if(day.code_) {
			const Handle icon{Panel::make_image(*context, row, k_day_icon)};
			Panel::upload(*context, icon, format("weather-icons/{}", OpenMeteo::get_icon(*day.code_, true)), k_day_icon);
			context->set_pos(icon, k_day_icon_x, (k_day_height - k_day_icon) / 2.f);
			if(day.rain_ && *day.rain_ >= k_rain_worth_saying)
				put_text(row, fonts.caption_, k_rain_color, format("{}%", *day.rain_), k_rain_x, false);
		}
		put_text(row, fonts.body_, Panel::k_secondary, Weather::format_temperature(day.low_), k_low_end, true);
		build_range(row, day, lowest, highest, i == 0 ? optional{forecast.temperature_} : nullopt);
		put_text(row, fonts.body_, Panel::k_primary, Weather::format_temperature(day.high_), Panel::k_content, true);
	}
}

void build_separator() {
	const Handle line{make_line({}, k_line_height)};
	context->create_rect(line, {.frame_ = {.width_ = Panel::k_content, .height_ = k_line_height}, .color_ = Panel::k_fill});
}

span<const OpenMeteo::Day> get_week(const OpenMeteo::Forecast& forecast) {
	const auto week{OpenMeteo::get_week(forecast, floor<seconds>(system_clock::now()))};
	return week.first(min(week.size(), k_days));
}

Handle make_text_button(Handle parent, string_view text, Object::EventCallback on_click) {
	const Handle button{Panel::make_button(
		*context, parent, {.height_ = Panel::k_button}, Panel::k_button / 2.f, Panel::Style::Filled, on_click)};
	context->set_layout(button,
		{.padding_ = Object::Insets::xy(k_button_padding, 0.f),
		 .align_   = Object::Alignment::Center,
		 .justify_ = Object::Justify::Center});
	context->set_size_mode(button, Object::Axis::Horizontal, Object::SizeMode::Fit);
	make_text(button, fonts.body_, Panel::k_primary, text);
	return button;
}

void build_message() {
	const Handle row{make_line({.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween}, k_message_height)};
	if(Weather::has_place() || !chosen.empty()) {
		const bool is_loading{Weather::get_note().empty()};
		make_text(row, fonts.body_, Panel::k_secondary,
			is_loading ? "Loading the weather…" : "The weather appears once you’re connected.");
		return;
	}
	make_text(row, fonts.body_, Panel::k_secondary, "Where are you?");
	make_text_button(row, "Choose City", [](const Object::Event&) { open_search(); });
}

// ---- The city ---------------------------------------------------------------

float get_list_top() {
	return Panel::k_padding + Panel::k_button + Panel::k_gap;
}

void close_search() {
	is_searching = false;
	field.stop();
	list.stop();
	cities.clear();
	WeatherView::refresh();
}

void on_city(size_t index) {
	Weather::use_city(cities[index]);
	chosen = cities[index].name_;
	close_search();
}

void on_found(Weather::Cities found) {
	if(!is_searching)
		return;
	search = found ? Search::Done : Search::Failed;
	cities = found ? std::move(*found) : vector<OpenMeteo::City>{};
	WeatherView::refresh();
}

void on_submit(string_view text) {
	const size_t from{text.find_first_not_of(' ')};
	if(from == string_view::npos)
		return;
	search = Search::Running;
	cities.clear();
	Weather::find_cities(string{text.substr(from)}, on_found);
	WeatherView::refresh();
}

void open_search() {
	is_searching = true;
	search       = Search::Idle;
	WeatherView::refresh();
}

// The field stays while the answers under it change, so that typing goes on.
void build_search() {
	if(!field.is_started()) {
		if(content)
			context->destroy(content);
		content = context->create_group(root, {.width_ = Panel::k_width});
		context->set_size_mode(content, Object::Axis::Horizontal, Object::SizeMode::Grow);
		context->set_size_mode(content, Object::Axis::Vertical, Object::SizeMode::Grow);
		const Handle header{context->create_group(content,
			{.x_ = Panel::k_padding, .y_ = Panel::k_padding, .width_ = Panel::k_content, .height_ = Panel::k_button})};
		context->set_layout(header, {.spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center});
		Panel::make_back(*context, header, [](const Object::Event&) { close_search(); });
		field.start(*context, header,
			{.font_ = fonts.body_, .placeholder_ = "City", .width_ = k_field_width, .on_submit_ = on_submit, .on_cancel_ = close_search});
	}
	if(message)
		context->destroy(exchange(message, {}));
	list.stop();
	if(!cities.empty()) {
		vector<RowList::Item> items{};
		for(const OpenMeteo::City& city : cities)
			items.push_back({.icon_ = {}, .text_ = city.name_, .note_ = city.region_});
		list.start(*context, content,
			{.font_ = fonts.body_, .note_font_ = fonts.caption_, .x_ = Panel::k_padding, .y_ = get_list_top(), .on_choose_ = on_city},
			std::move(items));
		return;
	}
	message = context->create_group(content,
		{.x_ = Panel::k_padding, .y_ = get_list_top(), .width_ = Panel::k_content, .height_ = k_message_height});
	context->set_layout(message, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween});
	const auto text{[] -> string_view {
		switch(search) {
			case Search::Idle: return "Type a city and press Return.";
			case Search::Running: return "Searching…";
			case Search::Done: return "No city of that name.";
			case Search::Failed: return "The search needs the internet. Try again.";
		}
		return {};
	}()};
	make_text(message, fonts.body_, Panel::k_secondary, text);
	if(search == Search::Idle)
		make_text_button(message, Config::get_config().weather_fahrenheit ? "Use °C" : "Use °F", [](const Object::Event&) {
			Weather::toggle_unit();
			close_search();
		});
}

void on_tick() {
	ticker = {};
	WeatherView::refresh();
}

void build() {
	if(is_searching) {
		built_height = WeatherView::get_height();
		build_search();
		return;
	}
	if(content)
		context->destroy(content);
	message = {};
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
	built_height = WeatherView::get_height();
	if(forecast) {
		const auto outlook{OpenMeteo::get_outlook(*forecast, floor<seconds>(system_clock::now()), k_hours)};
		build_now(*forecast, outlook);
		build_hours(*forecast, outlook);
		if(const auto week{get_week(*forecast)}; !week.empty()) {
			build_separator();
			build_week(*forecast, week);
		}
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
	float body{k_message_height};
	if(is_searching)
		return get_list_top() + (cities.empty() ? body : RowList::get_height(cities.size())) + Panel::k_padding;
	if(const OpenMeteo::Forecast* const forecast{Weather::get_forecast()}) {
		body = k_now_height + Panel::k_gap + k_hours_height;
		if(const auto week{get_week(*forecast)}; !week.empty())
			body += 2.f * Panel::k_gap + k_line_height + static_cast<float>(week.size()) * k_day_height;
	}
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
	const float height{built_height};
	build();
	if(built_height != height)
		StateManager::refresh_size();
	Island::request_redraw(true);
}

void stop() {
	if(!content)
		return;
	Api::cancel_event(ticker);
	ticker = {};
	field.stop();
	list.stop();
	is_searching = false;
	cities.clear();
	message = {};
	context->destroy(content);
	context->clear_layout(root);
	content = {};
	root    = {};
}

}
