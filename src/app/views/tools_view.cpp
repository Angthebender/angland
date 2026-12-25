#include "app/views/tools_view.hpp"

#include <chrono>
#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/views/panel.hpp"
#include "app/weather.hpp"

using namespace std;
using Object::EventType;
using Object::Handle;

namespace {

constexpr float    k_glyph{20.f};
constexpr unsigned k_day_font{9};
constexpr float    k_day_y{12.6f}; // middle of the free part of the calendar's sheet, from the top of the glyph

Object::Context* context{};
FontHandle       day_font{};
Handle           row{};
Handle           weather{};
string           weather_file{};
void (*on_open)(ToolsView::Tool){};

string_view get_glyph(ToolsView::Tool tool) {
	switch(tool) {
		case ToolsView::Tool::Calendar: return "glyph-icons/calendar";
		case ToolsView::Tool::Weather: return "weather-icons/partly-day";
		case ToolsView::Tool::Timer: return "glyph-icons/stopwatch";
		case ToolsView::Tool::Wallpaper: return "glyph-icons/picture";
		case ToolsView::Tool::Activity: return "glyph-icons/pulse";
		case ToolsView::Tool::Controls: return "glyph-icons/sliders";
		case ToolsView::Tool::Settings: return "glyph-icons/gear";
	}
	unreachable();
}

// The sheet shows what day it is. The page never stays open over midnight for long enough to matter: it is built anew
// each time the pill comes to rest on it.
void write_day(Handle icon) {
	if(!day_font.id_)
		day_font = Api::load_font("Inter", k_day_font, Text::Weight::DemiBold);
	const auto   today{chrono::floor<chrono::days>(chrono::current_zone()->to_local(chrono::system_clock::now()))};
	const Handle text{Widgets::make_text(*context, icon, day_font, Panel::k_primary)};
	context->text(text).set_text(to_string(static_cast<unsigned>(chrono::year_month_day{today}.day())));
	const Widgets::Ink ink{Widgets::get_ink(day_font, "0")};
	context->set_pos(text,
		(k_glyph - context->text(text).get_texture_width()) / 2.f,
		round(k_day_y - (ink.top_ + ink.bottom_) / 2.f));
}

void on_click(const Object::Event& e) {
	const auto tool{static_cast<ToolsView::Tool>(e.tag_)};
	on_open(e.button_ == Object::Button::Right ? ToolsView::Tool::Controls : tool);
}

}

namespace ToolsView {

void start(Object::Context& ctx, Handle page, void (*arg_on_open)(Tool), void (*on_drag)(const Object::Event&)) {
	stop();
	context = &ctx;
	on_open = arg_on_open;
	row     = ctx.create_group(page, {.x_ = -k_width / 2.f, .width_ = k_width, .height_ = Widgets::k_page_height});
	float x{k_margin};
	for(const Tool tool : k_tools) {
		const Handle button{Panel::make_button(ctx,
			row,
			{.x_ = x, .y_ = k_margin, .width_ = k_button, .height_ = k_button},
			k_button / 2.f,
			Panel::Style::Plain,
			on_click,
			to_underlying(tool))};
		// Events do not bubble, and a swipe may begin anywhere on the pill.
		ctx.on(button, EventType::DragStart | EventType::Drag | EventType::DragEnd, on_drag);
		const Handle icon{Panel::make_image(ctx, button, k_glyph)};
		ctx.image(icon).set_tint(Panel::k_primary);
		Panel::upload(ctx, icon, get_glyph(tool), k_glyph);
		if(tool == Tool::Calendar)
			write_day(icon);
		else if(tool == Tool::Weather)
			weather = icon;
		x += k_button + k_gap;
	}
	refresh_weather();
}

void stop() {
	if(row)
		context->destroy(row);
	row     = {};
	weather = {};
	weather_file.clear();
}

bool is_alive() {
	return static_cast<bool>(row);
}

void refresh_weather() {
	const OpenMeteo::Forecast* const forecast{Weather::get_forecast()};
	if(!weather || !forecast)
		return;
	string file{format("weather-icons/{}", OpenMeteo::get_icon(forecast->code_, forecast->is_day_))};
	if(file == weather_file)
		return;
	weather_file = std::move(file);
	Panel::upload(*context, weather, weather_file, k_glyph);
	Island::request_redraw(true);
}

}
