#include "app/views/tools_view.hpp"

#include <chrono>
#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/plugins.hpp"
#include "app/views/palette.hpp"
#include "app/views/panel.hpp"
#include "app/views/plugin_items.hpp"
#include "app/weather.hpp"
#include "backend/timer.hpp"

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
Handle           day{}; // the number on the sheet
Timer::EventHandle midnight{};

struct PluginTool {
	string id_{};
	Handle icon_{};
};
vector<PluginTool> plugins{};

string           weather_file{};
void (*on_open)(ToolsView::Tool){};

string_view get_glyph(ToolsView::Tool tool) {
	switch(tool) {
		case ToolsView::Tool::Apps: return "glyph-icons/apps";
		case ToolsView::Tool::Calendar: return "glyph-icons/calendar";
		case ToolsView::Tool::Weather: return "weather-icons/partly-day";
		case ToolsView::Tool::Timer: return "glyph-icons/stopwatch";
		case ToolsView::Tool::Wallpaper: return "glyph-icons/picture";
		case ToolsView::Tool::Activity: return "glyph-icons/pulse";
		case ToolsView::Tool::Controls: return "glyph-icons/sliders";
		case ToolsView::Tool::Settings: return "glyph-icons/gear";
		case ToolsView::Tool::Power: return "glyph-icons/power";
	}
	unreachable();
}

void on_midnight();

// The sheet shows what day it is, and one timer turns the leaf.
void write_day(Handle icon) {
	if(!day_font.id_)
		day_font = Api::load_font("Inter", k_day_font, Text::Weight::DemiBold);
	const auto   today{chrono::floor<chrono::days>(chrono::current_zone()->to_local(chrono::system_clock::now()))};
	if(!day)
		day = Widgets::make_text(*context, icon, day_font, Panel::k_primary);
	const Handle text{day};
	context->text(text).set_text(to_string(static_cast<unsigned>(chrono::year_month_day{today}.day())));
	const Widgets::Ink ink{Widgets::get_ink(day_font, "0")};
	context->set_pos(text,
		(k_glyph - context->text(text).get_texture_width()) / 2.f,
		round(k_day_y - (ink.top_ + ink.bottom_) / 2.f));
	const auto tomorrow{chrono::current_zone()->to_sys(chrono::local_time<chrono::seconds>{today + chrono::days{1}}, chrono::choose::latest)};
	Api::cancel_event(midnight);
	midnight = Api::push_event(
		chrono::ceil<chrono::microseconds>(tomorrow + chrono::seconds{1} - chrono::system_clock::now()), on_midnight, 0.f);
}

void on_midnight() {
	midnight = {};
	write_day({});
	Island::request_redraw(true);
}

void on_click(const Object::Event& e) {
	if(e.tag_ >= ToolsView::k_tools.size() && e.button_ != Object::Button::Right) {
		if(const size_t index{e.tag_ - ToolsView::k_tools.size()}; index < plugins.size())
			Plugins::click(plugins[index].id_);
		return;
	}
	const auto tool{static_cast<ToolsView::Tool>(e.tag_)};
	on_open(e.button_ == Object::Button::Right ? ToolsView::Tool::Controls : tool);
}

}

namespace ToolsView {

void start(Object::Context& ctx, Handle page, void (*arg_on_open)(Tool), void (*on_drag)(const Object::Event&)) {
	stop();
	context = &ctx;
	on_open = arg_on_open;
	const float width{get_width()};
	row = ctx.create_group(page, {.x_ = -width / 2.f, .width_ = width, .height_ = Widgets::k_page_height});
	float      x{k_margin};
	const auto make_tool = [&](size_t tag) {
		const Handle button{Panel::make_button(ctx,
			row,
			{.x_ = x, .y_ = k_margin, .width_ = k_button, .height_ = k_button},
			k_button / 2.f,
			Panel::Style::Plain,
			on_click,
			static_cast<uint32_t>(tag))};
		// Events do not bubble, and a swipe may begin anywhere on the pill.
		ctx.on(button, EventType::DragStart | EventType::Drag | EventType::DragEnd, on_drag);
		const Handle icon{Panel::make_image(ctx, button, k_glyph)};
		ctx.image(icon).set_tint(Panel::k_primary);
		x += k_button + k_gap;
		return icon;
	};
	for(const Tool tool : k_tools) {
		const Handle icon{make_tool(to_underlying(tool))};
		Panel::upload(ctx, icon, get_glyph(tool), k_glyph);
		if(tool == Tool::Calendar)
			write_day(icon);
		else if(tool == Tool::Weather)
			weather = icon;
	}
	for(const Plugins::Entry& entry : Plugins::get_entries(Plugins::Place::Tools)) {
		const Handle icon{make_tool(k_tools.size() + plugins.size())};
		if(!load_plugin_icon(ctx, icon, entry.icon_, k_glyph))
			Panel::upload(ctx, icon, "glyph-icons/puzzle", k_glyph);
		plugins.push_back({.id_ = entry.id_, .icon_ = icon});
	}
	refresh_plugins();
	refresh_weather();
}

void stop() {
	if(row)
		context->destroy(row);
	row     = {};
	weather = {};
	day     = {};
	Api::cancel_event(midnight);
	midnight = {};
	weather_file.clear();
	plugins.clear();
}

float get_width() {
	const size_t count{k_tools.size() + (row ? plugins.size() : Plugins::get_entries(Plugins::Place::Tools).size())};
	return 2.f * k_margin + static_cast<float>(count) * (k_button + k_gap) - k_gap;
}

void refresh_plugins() {
	if(plugins.empty())
		return;
	for(const Plugins::Entry& entry : Plugins::get_entries(Plugins::Place::Tools))
		for(const PluginTool& tool : plugins)
			if(tool.id_ == entry.id_)
				context->image(tool.icon_).set_tint(entry.reading_.level_ == Plugin::Level::Error ? Panel::k_red
					: entry.reading_.level_ == Plugin::Level::Warning ? Palette::k_orange : Panel::k_primary);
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
