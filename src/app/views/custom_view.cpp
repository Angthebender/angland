#include "app/views/custom_view.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/settings.hpp"
#include "app/views/music_parts.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"
#include "app/weather.hpp"
#include "backend/app_info.hpp"
#include "backend/sysinfo/sysinfo.hpp"
#include "backend/sysinfo/usage.hpp"
#include "backend/wminfo/wminfo.hpp"
#include "graphics/image.hpp"
#include "graphics/renderer.hpp"
#include "graphics/text.hpp"
#include "music/media.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

constexpr float k_icon{22.f};
constexpr float k_battery_icon{28.f}; // the battery is wide and flat, so it needs a larger cell to read
constexpr float k_icon_gap{5.f};
constexpr float k_padding{19.f};
constexpr float k_width_step{8.f};

// The cover and the bars, as large as on the music page.
constexpr float k_cover{MusicParts::k_pill_art};
constexpr float k_cover_gap{8.f};
constexpr float k_music_width{k_cover + k_cover_gap + Widgets::bars_width(Widgets::k_bars_compact)};

// All waves are always there and the silent ones dimmed, so the number beside them stays where it is.
constexpr array<string_view, 4> k_volume_waves{
	"custom-icons/volume-0.png",
	"custom-icons/volume-1.png",
	"custom-icons/volume-2.png",
	"custom-icons/volume-3.png",
};
constexpr string_view k_volume_muted{"custom-icons/volume-mute.png"};

constexpr uint8_t k_busy_warning{80};
constexpr uint8_t k_busy_error{95};
constexpr uint8_t k_battery_warning{20};
constexpr uint8_t k_battery_error{10};

constexpr float   k_workspace_rect_width{5.f};
constexpr float   k_workspace_rect_height{4.f};
constexpr float   k_workspace_rect_gap{2.f};
constexpr float   k_workspace_rect_radius{1.5f};
constexpr float   k_workspace_gap{7.f};
constexpr float   k_workspace_pitch{k_workspace_rect_width + k_workspace_gap};
constexpr uint8_t k_column_max_rect{3};
constexpr float   k_column_height{
	k_column_max_rect * (k_workspace_rect_height + k_workspace_rect_gap) - k_workspace_rect_gap,
};

// Compositors that publish no window counts get a row of dots instead; the active one stretches into a pill.
constexpr float k_dot_size{6.f};
constexpr float k_dot_active_width{20.f};
constexpr float k_dot_gap{5.f};
constexpr float k_dot_pitch{k_dot_size + k_dot_gap};
constexpr float k_dot_alpha{.4f};

constexpr float  k_active_alpha{1.f};
constexpr float  k_occupied_alpha{.55f};
constexpr float  k_empty_alpha{.15f};
constexpr Timing k_fade{.duration_ = 250.f, .ease_ = Ease::OutCubic};
constexpr Timing k_slide{.duration_ = 320.f, .ease_ = Ease::OutCubic};

// The focused window's app: a window glyph and the app's name, white like the readings.
constexpr float  k_app_name_max{200.f};
constexpr Color  k_desktop_color{1.f, 1.f, 1.f, .5f};
constexpr size_t k_app_cache_size{8};

// CPU needs a second sample, so the first refresh comes early instead of a whole interval later.
constexpr milliseconds k_first_refresh{250};

enum class Level : uint8_t {
	Normal,
	Warning,
	Error,
	Faded, // out of date
};

struct Item {
	string_view sprite_{};
	float       size_{k_icon};
	Handle      group_{}, icon_{}, value_{};
	Handle      cell_{}; // around the value of a reading that changes all the time
	float       cell_width_{};
	Level       level_{};
};

// Every column from workspace 1 to the last sits on a strip; a clipping viewport shows `count_` of them, and
// moving the window slides the strip instead of rebuilding, so it is clear which way the workspaces went.
struct Workspaces {
	Handle                                    root_{};    // viewport in the row
	Handle                                    strip_{};   // child of root_, which has no layout, so x sticks
	array<Handle, WmInfo::k_workspace_count>  columns_{}; // index = workspace id - 1; a dot in dots mode
	array<uint8_t, WmInfo::k_workspace_count> rects_{};   // squares per column; 0 past the last one
	float                                     view_w_{};  // viewport width
	bool                                      is_dots_{};
	size_t                                    first_{}; // index of the leftmost shown workspace
	size_t                                    count_{}; // columns the viewport shows
	bool                                      is_placed_{};
};

struct WindowItem {
	Item   item_{};
	string app_id_{};   // app shown now
	string app_text_{}; // text of the value, elided
	bool   is_shown_{};
};

struct ClockItem {
	Handle text_{};
	string shown_{};
	float  date_width_{}; // what leaving the date out saves
	bool   is_short_{};   // only the time, because the row is too long for the island
};

struct Music {
	Handle            root_{};
	MusicParts::Cover cover_{};
	Widgets::Bars     bars_{};
	bool              is_listening_{};
};

struct CachedApp {
	string app_id_{};
	string name_{};
};

Object::Context*  context{};
FontHandle        font{};
Handle            row{};
Item              cpu{}, memory{}, battery{}, weather{}, volume{};
string            weather_sprite{}; // what weather.sprite_ points to
Workspaces        workspaces{};
ClockItem         clock_item{};
Music             music{};
WindowItem        window{};
vector<CachedApp> app_cache{}; // the most recently looked up apps, oldest first

Timer::EventHandle ticker{};

float width{Widgets::k_page_min_width};

void (*on_resize)(){};

Color color_of(Level l) {
	switch(l) {
		case Level::Normal:
			return Color::k_white;
		case Level::Warning:
			return {1.f, .62f, .04f, 1.f};
		case Level::Error:
			return {1.f, .27f, .23f, 1.f};
		case Level::Faded:
			return Panel::k_secondary;
	}
	unreachable();
}

Level busy_level(optional<uint8_t> v) {
	if(!v || *v < k_busy_warning)
		return Level::Normal;
	return *v < k_busy_error ? Level::Warning : Level::Error;
}

Level battery_level(uint8_t v, bool is_plugged) {
	if(is_plugged || v > k_battery_warning)
		return Level::Normal;
	return v > k_battery_error ? Level::Warning : Level::Error;
}

void load_icon(const Item& item) {
	const float scale{Renderer::get_text_scale()};
	const int   side{max(1, static_cast<int>(lround(item.size_ * scale)))};
	const auto  path{format("{}/{}", ANGLAND_RESOURCE_DIR, item.sprite_)};
	const auto  px{Image::load_strip(path.c_str(), 1, side)};
	if(!px)
		return;

	int left{px->width_}, right{-1};
	for(int y{}; y < px->height_; ++y)
		for(int x{}; x < px->width_; ++x)
			if(px->data_[static_cast<size_t>(y * px->width_ + x)] > 8) {
				left  = min(left, x);
				right = max(right, x);
			}
	if(right < left)
		return;

	const float w{static_cast<float>(px->width_)};
	context->image(item.icon_)
		.set_pixels(px->width_, px->height_, px->format_, px->data_, scale)
		.set_tint(color_of(item.level_))
		.set_uv({
			.u0_ = static_cast<float>(left) / w,
			.v0_ = 0.f,
			.u1_ = static_cast<float>(right + 1) / w,
			.v1_ = 1.f,
		});
	context->set_size(item.icon_, static_cast<float>(right + 1 - left) / w * item.size_, item.size_);
}

Item make_item(string_view sprite, float size = k_icon) {
	Item item{.sprite_ = sprite, .size_ = size};
	item.group_ = context->create_group(row, Frame{.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = 0.f});
	context->set_size_mode(item.group_, Object::Axis::Horizontal, Object::SizeMode::Fit);
	context->set_size_mode(item.group_, Object::Axis::Vertical, Object::SizeMode::Fit);
	context->set_layout(item.group_, Widgets::row(k_icon_gap));

	item.icon_ = context->create_image(item.group_,
		Object::ImageDesc{.frame_ = {.x_ = 0.f, .y_ = 0.f, .width_ = size, .height_ = size}});
	context->set_size_mode(item.icon_, Object::Axis::Horizontal, Object::SizeMode::Fixed);
	context->set_size_mode(item.icon_, Object::Axis::Vertical, Object::SizeMode::Fixed);
	item.value_ = Widgets::make_text(*context, item.group_, font, Color::k_white);
	load_icon(item);
	return item;
}

// Room for any two digits: a reading that goes from 9 to 10 % would otherwise resize the island every second.
float busy_cell_width() {
	float digit{};
	for(const char c : string_view{"0123456789"})
		digit = max(digit, Text::draw({&c, 1}, font).advance_x_);
	return ceil(digit * 2.f + Text::draw("%", font).advance_x_);
}

Item make_busy_item(string_view sprite) {
	Item item{make_item(sprite)};
	item.cell_width_ = busy_cell_width();
	item.cell_       = context->create_group(
		item.group_, Frame{.x_ = 0.f, .y_ = 0.f, .width_ = item.cell_width_, .height_ = Widgets::k_page_height});
	Object::LayoutData layout{Widgets::row(0.f)};
	layout.justify_ = Object::Justify::Start;
	context->set_layout(item.cell_, layout);
	context->detach(item.value_);
	context->attach(item.value_, item.cell_);
	return item;
}

float alpha_of(const WmInfo::Workspace& ws, bool is_active) {
	if(is_active)
		return k_active_alpha;
	return ws.window_count > 0 ? k_occupied_alpha : k_empty_alpha;
}

// One square per window up to the cap; an empty workspace still keeps one square as its placeholder.
uint8_t rects_of(const WmInfo::Workspace& ws) {
	return static_cast<uint8_t>(clamp<uint16_t>(ws.window_count, 1, k_column_max_rect));
}

// Fixed height with squares packed at the bottom, so every column shares one baseline.
Handle make_column(Object::Context& ctx, uint8_t n, float alpha) {
	const Handle column{ctx.create_group(workspaces.strip_,
		Frame{.x_ = 0.f, .y_ = 0.f, .width_ = k_workspace_rect_width, .height_ = k_column_height})};

	Object::LayoutData layout{};
	layout.dir_     = Object::Direction::Column;
	layout.spacing_ = k_workspace_rect_gap;
	layout.align_   = Object::Alignment::Center;
	layout.justify_ = Object::Justify::End;
	ctx.set_layout(column, layout);

	const Object::RectDesc rect_desc{
		.frame_{.x_ = 0.f, .y_ = 0.f, .width_ = k_workspace_rect_width, .height_ = k_workspace_rect_height},
		.color_  = {1.f, 1.f, 1.f, alpha},
		.radius_ = k_workspace_rect_radius,
	};
	for(uint8_t i{}; i < n; ++i)
		ctx.create_rect(column, rect_desc);

	return column;
}

Handle make_dot(Object::Context& ctx, bool is_active, float alpha) {
	return ctx.create_rect(workspaces.strip_,
		Object::RectDesc{
			.frame_{.x_ = 0.f, .y_ = 0.f, .width_ = is_active ? k_dot_active_width : k_dot_size, .height_ = k_dot_size},
			.color_  = {1.f, 1.f, 1.f, alpha},
			.radius_ = k_dot_size * .5f,
		});
}

// Where the readings' baseline lies: each value's line is centered on the page, whatever its letters.
float baseline_y() {
	const Text::Metrics m{Text::get_metrics(font)};
	return (Widgets::k_page_height + m.ascender_ - m.descender_) * .5f;
}

// Destroys every child; always takes the current first child, since destroying invalidates the range.
void clear_children(Object::Context& ctx, Handle parent) {
	while(true) {
		const auto range{ctx.children(parent)};
		const auto it{range.begin()};
		if(it == range.end())
			return;
		ctx.destroy(*it);
	}
}

// Recreates the strip for one style: dots are centered on the page, columns stand on the text baseline.
void make_strip(bool is_dots) {
	Object::Context& ctx{*context};
	Workspaces&      ws{workspaces};
	clear_children(ctx, ws.root_);
	const Handle root{ws.root_};
	ws          = {};
	ws.root_    = root;
	ws.is_dots_ = is_dots;

	const float y{is_dots ? 0.f : baseline_y() - k_column_height};
	const float h{is_dots ? Widgets::k_page_height : k_column_height};
	ws.strip_ = ctx.create_group(ws.root_, Frame{.x_ = 0.f, .y_ = y, .width_ = 0.f, .height_ = h});
	Object::LayoutData layout{};
	layout.dir_     = Object::Direction::Row;
	layout.spacing_ = is_dots ? k_dot_gap : k_workspace_gap;
	layout.align_   = is_dots ? Object::Alignment::Center : Object::Alignment::End;
	ctx.set_layout(ws.strip_, layout);
	ctx.set_size_mode(ws.strip_, Object::Axis::Horizontal, Object::SizeMode::Fit);
}

void show(Item& item, string_view text, Level level) {
	if(!item.group_)
		return;
	context->text(item.value_).set_text(text.empty() ? "--" : text);
	if(item.cell_)
		context->set_size(item.cell_,
			max(item.cell_width_, context->text(item.value_).get_texture_width()),
			Widgets::k_page_height);
	if(item.level_ == level)
		return;
	item.level_ = level;
	context->text(item.value_).set_color(color_of(level));
	context->image(item.icon_).set_tint(color_of(level));
}

void show_battery() {
	const auto p{SysInfo::get_power()};
	if(!battery.group_ || !p || !p->battery_)
		return;
	const string_view sprite{
		p->is_plugged_ ? "charging-icons/static/battery-charging.png" : "charging-icons/static/battery.png"};
	if(battery.sprite_ != sprite) {
		battery.sprite_ = sprite;
		load_icon(battery);
	}
	show(battery, format("{}%", *p->battery_), battery_level(static_cast<uint8_t>(*p->battery_), p->is_plugged_));
}

// The picture and the temperature; one from hours ago is dimmed and says how old it is.
void show_weather() {
	if(!weather.group_)
		return;
	context->set_visible(weather.group_, Weather::has_place());
	const OpenMeteo::Forecast* const forecast{Weather::get_forecast()};
	if(!forecast)
		return show(weather, {}, Level::Normal);
	if(string sprite{format("weather-icons/{}.png", OpenMeteo::get_icon(forecast->code_, forecast->is_day_))};
		sprite != weather_sprite) {
		weather_sprite  = std::move(sprite);
		weather.sprite_ = weather_sprite;
		load_icon(weather);
	}
	const string temperature{Weather::format_temperature(forecast->temperature_)};
	if(!Weather::is_stale())
		return show(weather, temperature, Level::Normal);
	const seconds age{Weather::get_age()};
	const string  since{age < days{1} ? format("{}h", max<int64_t>(round<hours>(age).count(), 1))
		: format("{}d", floor<days>(age).count())};
	show(weather, format("{} · {}", temperature, since), Level::Faded);
}

size_t wave_count(float level) {
	constexpr size_t k_most{k_volume_waves.size() - 1};
	return min(static_cast<size_t>(ceil(max(level, 0.f) * static_cast<float>(k_most))), k_most);
}

void show_volume() {
	if(!volume.group_)
		return;
	const auto v{SysInfo::get_volume()};
	context->set_visible(volume.group_, v.has_value());
	if(!v)
		return;
	const string_view sprite{v->is_muted_ ? k_volume_muted : k_volume_waves[wave_count(v->level_)]};
	if(volume.sprite_ != sprite) {
		volume.sprite_ = sprite;
		load_icon(volume);
	}
	show(volume, format("{}%", lround(v->level_ * 100.f)), v->is_muted_ ? Level::Faded : Level::Normal);
}

// "Thu Dec 24  9:41 am", in the order of the Mac's menu bar.
void show_clock() {
	if(!clock_item.text_)
		return;
	const auto   now{floor<seconds>(current_zone()->to_local(system_clock::now()))};
	const auto   today{floor<days>(now)};
	const string date{format("{:%a %b} {}  ", today, static_cast<unsigned>(year_month_day{today}.day()))};
	string       text{(clock_item.is_short_ ? string{} : date) + Widgets::format_time(now)};
	if(text == clock_item.shown_)
		return;
	clock_item.date_width_ = Text::draw(date, font).advance_x_;
	clock_item.shown_      = std::move(text);
	context->text(clock_item.text_).set_text(clock_item.shown_);
}

void show_music() {
	const auto* state{Media::get_state()};
	context->set_visible(music.root_, state && state->has_player_);
}

void make_music() {
	music.root_ = context->create_group(
		row, Frame{.x_ = 0.f, .y_ = 0.f, .width_ = k_music_width, .height_ = Widgets::k_page_height});
	music.cover_ = MusicParts::make_cover(*context, music.root_);
	context->set_pos(music.cover_.group_, 0.f, MusicParts::k_pill.art_.y_);
	for(const Handle h : {music.cover_.tile_, music.cover_.art_}) {
		context->set_size(h, k_cover, k_cover);
		context->set_prop(h, Prop::Radius, MusicParts::k_pill.art_radius_);
	}
	context->set_size(music.cover_.note_, MusicParts::k_pill.note_, MusicParts::k_pill.note_);
	music.bars_ = Widgets::make_bars(*context, music.root_, Widgets::k_bars_compact,
		k_music_width - Widgets::bars_width(Widgets::k_bars_compact) * .5f, MusicParts::k_pill.bars_y_);
	MusicParts::refresh_cover(*context, music.cover_);
	show_music();
}

// Measures the row; if it is too long for the island, the date is the first thing to go.
float measure() {
	context->layout();
	const float content{context->get_frame(row).width_};
	if(!clock_item.text_)
		return content;
	const float full{content + (clock_item.is_short_ ? clock_item.date_width_ : 0.f)};
	const bool  should_shorten{full + k_padding * 2.f > Widgets::get_page_max_width()};
	if(should_shorten == clock_item.is_short_)
		return content;
	clock_item.is_short_ = should_shorten;
	show_clock();
	context->layout();
	return context->get_frame(row).width_;
}

// Measures the row now instead of next frame, re-centers it and reports a width change.
void relayout() {
	if(!row)
		return;
	const float content{measure()};
	context->set_pos(row, -content * .5f, 0.f);

	const float stepped{ceil((content + k_padding * 2.f) / k_width_step) * k_width_step};
	const float w{clamp(stepped, Widgets::k_page_min_width, Widgets::get_page_max_width())};
	if(w == width)
		return;
	width = w;
	if(on_resize)
		on_resize();
}

void fade(Handle h, Prop p, float to) {
	context->animate(Object::TAnimDesc{.h_ = h, .to_ = to, .t_ = k_fade, .delay_ = 0.f, .p_ = p});
}

// Rebuilds the columns when their squares change, otherwise fades their colors; then slides the strip to the
// window around the active workspace and fades columns in and out at the viewport edges. Without window counts
// the columns are dots and the active one springs into a pill, pushing its neighbours aside.
void redraw_workspace_bar() {
	if(!context || !workspaces.root_)
		return;

	if(const bool is_dots{!WmInfo::has_window_counts()}; is_dots != workspaces.is_dots_ || !workspaces.strip_)
		make_strip(is_dots);

	Workspaces&   ws{workspaces};
	const int32_t active{WmInfo::get_active_workspace()};
	const auto&   all{WmInfo::get_workspaces()};
	const auto    is_active = [active](size_t i) { return cmp_equal(i + 1, active); };
	const float   pitch{ws.is_dots_ ? k_dot_pitch : k_workspace_pitch};
	const float   gap{ws.is_dots_ ? k_dot_gap : k_workspace_gap};

	// Workspaces 1 up to the highest one in use, so each keeps its place while lower ones come and go. While a
	// window manager is connected, at least `limit` columns are shown, empty ones as placeholders.
	const size_t limit{min<size_t>(Settings::get_settings().custom_workspaces_, all.size())};
	size_t       last{WmInfo::is_active() ? limit : 0};
	for(size_t i{}; i < all.size(); ++i)
		if(all[i].is_present || is_active(i))
			last = max(last, i + 1);

	// Past the limit, a window of `count` columns centered on the active workspace, kept inside 1 to last.
	const size_t count{min(last, limit)};
	const auto   center{static_cast<ptrdiff_t>(active) - 1 - static_cast<ptrdiff_t>(count / 2)};
	const auto   first{static_cast<size_t>(clamp<ptrdiff_t>(center, 0, static_cast<ptrdiff_t>(last - count)))};
	const auto   is_shown = [](size_t i, size_t from, size_t n) { return i >= from && i < from + n; };

	// A dot counts as one square, so dots are rebuilt only when workspaces come or go.
	array<uint8_t, WmInfo::k_workspace_count> rects{};
	for(size_t i{}; i < last; ++i)
		rects[i] = ws.is_dots_ ? 1 : rects_of(all[i]);

	const auto alpha_at{[&](size_t i) {
		if(!ws.is_dots_)
			return alpha_of(all[i], is_active(i));
		return is_active(i) ? k_active_alpha : k_dot_alpha;
	},};

	const bool is_rebuilt{rects != ws.rects_};
	if(is_rebuilt) {
		clear_children(*context, ws.strip_);
		ws.columns_ = {};
		ws.rects_   = rects;
		for(size_t i{}; i < last; ++i) {
			ws.columns_[i] =
				ws.is_dots_ ? make_dot(*context, is_active(i), alpha_at(i)) : make_column(*context, rects[i], alpha_at(i));
			// New columns start as the old window showed them, so the fade below still plays.
			context->set_opacity(ws.columns_[i], ws.is_placed_ && is_shown(i, ws.first_, ws.count_) ? 1.f : 0.f);
		}
	} else {
		for(size_t i{}; i < last; ++i) {
			if(ws.is_dots_) {
				fade(ws.columns_[i], Prop::ColorA, alpha_at(i));
				context->animate(Object::SAnimDesc{.h_ = ws.columns_[i],
					.to_                               = is_active(i) ? k_dot_active_width : k_dot_size,
					.s_                                = Springs::k_smooth,
					.delay_                            = 0.f,
					.p_                                = Prop::W,});
				continue;
			}
			for(const Handle rect : context->children(ws.columns_[i]))
				fade(rect, Prop::ColorA, alpha_at(i));
		}
	}

	for(size_t i{}; i < last; ++i) {
		const float opacity{is_shown(i, first, count) ? 1.f : 0.f};
		if(ws.is_placed_)
			fade(ws.columns_[i], Prop::Opacity, opacity);
		else
			context->set_opacity(ws.columns_[i], opacity);
	}

	const float x{-static_cast<float>(first) * pitch};
	if(!ws.is_placed_)
		context->set_prop(ws.strip_, Prop::X, x);
	else if(first != ws.first_)
		context->animate(Object::TAnimDesc{.h_ = ws.strip_, .to_ = x, .t_ = k_slide, .delay_ = 0.f, .p_ = Prop::X});

	ws.first_     = first;
	ws.is_placed_ = true;

	// The active dot is wider; when there is one it is always inside the window.
	const bool  has_pill{ws.is_dots_ && active >= 1 && is_shown(static_cast<size_t>(active - 1), first, count)};
	const float pill_extra{has_pill ? k_dot_active_width - k_dot_size : 0.f};
	const float view_w{count > 0 ? static_cast<float>(count) * pitch - gap + pill_extra : 0.f};
	if(count != ws.count_ || is_rebuilt || view_w != ws.view_w_) {
		context->set_size(ws.root_, view_w, Widgets::k_page_height);
		ws.count_  = count;
		ws.view_w_ = view_w;
		relayout();
	}

	Island::request_redraw(true);
}

// Looking an app up reads desktop entries, so the last few are kept for switching back and forth.
string get_app_name(string_view app_id) {
	if(const auto it{ranges::find(app_cache, app_id, &CachedApp::app_id_)}; it != app_cache.end())
		return it->name_;
	if(app_cache.size() >= k_app_cache_size)
		app_cache.erase(app_cache.begin());
	app_cache.push_back({.app_id_ = string{app_id}, .name_ = AppInfo::get_name(app_id)});
	return app_cache.back().name_;
}

// Shows the focused window's app as it is now; with nothing focused, a dimmed "Desktop".
void apply_window() {
	const string_view app_id{WmInfo::get_focused_window().app_id};
	if(window.is_shown_ && app_id == window.app_id_)
		return;
	window.app_id_   = app_id;
	window.is_shown_ = true;

	const bool  is_desktop{app_id.empty()};
	const Color color{is_desktop ? k_desktop_color : Color::k_white};
	const Item& item{window.item_};
	context->image(item.icon_).set_tint(color);
	context->text(item.value_).set_color(color);
	string text{Widgets::elide(is_desktop ? string{"Desktop"} : get_app_name(app_id), font, k_app_name_max)};
	if(text == window.app_text_)
		return;
	window.app_text_ = std::move(text);
	context->text(item.value_).set_text(window.app_text_);
}

// Another window of the same app changes nothing.
void on_focus_changed() {
	if(!window.item_.group_ || WmInfo::get_focused_window().app_id == window.app_id_)
		return;
	apply_window();
	relayout();
	Island::request_redraw(true);
}

void show_all() {
	show(cpu, SysInfo::Usage::get_cpu_text(), busy_level(SysInfo::Usage::get_cpu()));
	show(memory, SysInfo::Usage::get_memory_text(), busy_level(SysInfo::Usage::get_memory()));
	show_battery();
	show_weather();
	show_volume();
	show_clock();
}

void on_tick();

void schedule_tick(microseconds after) {
	ticker = Api::push_event(after, on_tick, 0);
}

void on_tick() {
	ticker = {};
	if(!row)
		return;
	SysInfo::Usage::sample();
	show_all();
	relayout();
	Island::request_redraw(true);
	microseconds after{seconds{Settings::get_settings().custom_interval_}};
	if(clock_item.text_) {
		// However seldom the readings are updated, the time changes with the minute.
		const auto now{system_clock::now()};
		after = min(after, ceil<microseconds>(floor<minutes>(now) + minutes{1} - now));
	}
	schedule_tick(after);
}

}

namespace CustomView {

void start(Object::Context& ctx, Handle page, FontHandle arg_font, void (*arg_on_resize)()) {
	stop();
	context = &ctx;
	font    = arg_font;

	row = ctx.create_group(page, Frame{.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = Widgets::k_page_height});
	ctx.set_layout(row, Widgets::row(static_cast<float>(Settings::get_settings().custom_gap_)));
	ctx.set_size_mode(row, Object::Axis::Horizontal, Object::SizeMode::Fit);

	WmInfo::set_listener([](const WmInfo::Update changed) {
		if(WmInfo::has_flag(changed, WmInfo::Update::Workspaces)
			|| WmInfo::has_flag(changed, WmInfo::Update::Active))
			redraw_workspace_bar();
		if(WmInfo::has_flag(changed, WmInfo::Update::Focus))
			on_focus_changed();
	});

	// Children are laid out in creation order, so the config order is the on-screen order.
	for(const Settings::CustomItem item : Settings::get_settings().custom_items_) {
		switch(item) {
			case Settings::CustomItem::Cpu:
				SysInfo::Usage::start();
				cpu = make_busy_item("custom-icons/cpu.png");
				break;
			case Settings::CustomItem::Ram:
				SysInfo::Usage::start();
				memory = make_busy_item("custom-icons/ram.png");
				break;

			case Settings::CustomItem::Workspaces: {
				// Without a backend for this compositor the item is left out, gap included.
				WmInfo::start();
				if(!WmInfo::is_active())
					break;

				workspaces.root_ = ctx.create_group(row,
					Frame{.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = Widgets::k_page_height});
				ctx.set_clip(workspaces.root_, true);

				make_strip(!WmInfo::has_window_counts());
				redraw_workspace_bar();
				break;
			}

			case Settings::CustomItem::Window:
				// Left out like the workspaces when the backend cannot tell which window has focus.
				WmInfo::start();
				if(!WmInfo::has_focused_window())
					break;
				window = {.item_ = make_item("custom-icons/window.png")};
				apply_window();
				break;

			case Settings::CustomItem::Weather:
				weather_sprite = "weather-icons/cloudy.png";
				weather        = make_item(weather_sprite);
				break;

			case Settings::CustomItem::Battery:
				if(const auto p{SysInfo::get_power()}; p && p->battery_)
					battery = make_item("charging-icons/static/battery.png", k_battery_icon);
				break;

			case Settings::CustomItem::Clock:
				clock_item.text_ = Widgets::make_text(ctx, row, font, Color::k_white);
				break;

			case Settings::CustomItem::Volume:
				volume = make_item(k_volume_waves.back());
				break;

			case Settings::CustomItem::Music:
				make_music();
				break;
		}
	}

	show_all(); // Usage::start already took a sample
	// The caller reads the first width itself, so the callback is only set afterwards.
	relayout();
	on_resize = arg_on_resize;
	schedule_tick(duration_cast<microseconds>(k_first_refresh));
}

void stop() {
	if(!row)
		return;
	Api::cancel_event(ticker);
	ticker    = {};
	on_resize = {};
	SysInfo::Usage::stop();
	Widgets::hold_spectrum(music.is_listening_, false);
	WmInfo::set_listener(nullptr);
	WmInfo::stop();
	context->destroy(row);
	row        = {};
	cpu        = {};
	memory     = {};
	battery    = {};
	weather    = {};
	volume     = {};
	music      = {};
	workspaces = {};
	// Moved out so their strings are freed; assigning {} would keep the buffers.
	static_cast<void>(exchange(window, {}));
	static_cast<void>(exchange(clock_item, {}));
	vector<CachedApp>{}.swap(app_cache);
	string{}.swap(weather_sprite);
}

void refresh_weather() {
	if(!weather.group_)
		return;
	show_weather();
	relayout();
	Island::request_redraw(true);
}

void refresh_music(bool has_new_cover) {
	if(!music.root_)
		return;
	if(has_new_cover)
		MusicParts::refresh_cover(*context, music.cover_);
	show_music();
	relayout();
	Island::request_redraw(true);
}

void update_bars(bool is_active) {
	if(!music.root_)
		return;
	Widgets::hold_spectrum(music.is_listening_, is_active);
	Widgets::set_bars(*context, music.bars_, is_active);
}

bool has_music() {
	return static_cast<bool>(music.root_);
}

bool has_weather() {
	return weather.group_ && Weather::has_place();
}

bool is_weather_at(float x) {
	if(!has_weather())
		return false;
	const Frame area{context->get_absolute_frame(weather.group_)};
	const float margin{Settings::get_settings().custom_gap_ * .5f};
	return x >= area.x_ - margin && x < area.x_ + area.width_ + margin;
}

bool is_alive() {
	return static_cast<bool>(row);
}

float get_width() {
	return width;
}

}
