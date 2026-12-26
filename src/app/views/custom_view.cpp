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
#include "app/attention.hpp"
#include "app/island.hpp"
#include "app/settings.hpp"
#include "app/views/music_parts.hpp"
#include "app/views/panel.hpp"
#include "app/views/plugin_items.hpp"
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

// The rays grow with the light; the sun itself stays.
constexpr array<string_view, 3> k_suns{
	"custom-icons/brightness-1.png",
	"custom-icons/brightness-2.png",
	"custom-icons/brightness-3.png",
};

constexpr uint8_t k_busy_warning{80};
constexpr uint8_t k_busy_error{95};
constexpr uint8_t k_battery_warning{20};
constexpr uint8_t k_battery_error{10};

// A workspace is a dot; the one in use opens into a capsule with its number.
constexpr float k_dot_slot{8.f}; // every dot has this much room, whatever its size, so nothing shifts
constexpr float k_dot_gap{5.f};
constexpr float k_dot_bleed{3.f}; // around them, for one that calls
constexpr float k_dot_pitch{k_dot_slot + k_dot_gap};
constexpr float k_dot_empty{4.f};
constexpr float k_dot_occupied{6.f};
constexpr float k_dot_wanted{8.f};
constexpr float k_dot_wanted_start{1.7f}; // it calls once by shrinking from this scale
constexpr float k_capsule_width{26.f};
constexpr float k_capsule_height{22.f};
constexpr Color k_empty_color{1.f, 1.f, 1.f, .3f};
constexpr Color k_occupied_color{1.f, 1.f, 1.f, .6f};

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

struct Dot {
	Handle slot_{};
	Handle shape_{};
	Handle number_{};
	bool   is_wanted_{};
};

// Every dot from workspace 1 to the last sits on a strip; a clipping viewport shows `count_` of them, and moving the
// window slides the strip, so it is clear which way the workspaces went.
struct Workspaces {
	Handle      root_{};  // viewport in the row
	Handle      strip_{}; // child of root_, which has no layout, so x sticks
	vector<Dot> dots_{};  // index = workspace id - 1
	float       view_w_{};
	size_t      first_{}; // index of the leftmost shown workspace
	size_t      count_{}; // how many the viewport shows
	bool        is_placed_{};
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
Item              cpu{}, memory{}, battery{}, weather{}, volume{}, brightness{};
string            weather_sprite{}; // what weather.sprite_ points to
Workspaces        workspaces{};
PluginItems       plugins{};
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
			return Panel::k_primary;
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
	item.value_ = Widgets::make_text(*context, item.group_, font, Panel::k_primary);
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

Dot make_dot(size_t index) {
	Dot dot{};
	dot.slot_ = context->create_group(workspaces.strip_, {.width_ = k_dot_slot, .height_ = Widgets::k_page_height});
	context->set_layout(dot.slot_, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	dot.shape_ = context->create_rect(dot.slot_,
		{.frame_ = {.width_ = k_dot_empty, .height_ = k_dot_empty}, .color_ = k_empty_color, .radius_ = k_dot_empty / 2.f});
	context->set_layout(dot.shape_, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	dot.number_ = Widgets::make_text(*context, dot.shape_, font, Panel::k_primary);
	context->text(dot.number_).set_text(to_string(index + 1));
	context->set_opacity(dot.number_, 0.f);
	return dot;
}

void make_strip() {
	workspaces.strip_ = context->create_group(workspaces.root_, {.width_ = 0.f, .height_ = Widgets::k_page_height});
	context->set_layout(workspaces.strip_, Widgets::row(k_dot_gap));
	context->set_size_mode(workspaces.strip_, Object::Axis::Horizontal, Object::SizeMode::Fit);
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

void show_brightness() {
	if(!brightness.group_)
		return;
	const auto b{SysInfo::get_brightness()};
	context->set_visible(brightness.group_, b.has_value());
	if(!b)
		return;
	const size_t      step{min(static_cast<size_t>(clamp(*b, 0.f, 1.f) * static_cast<float>(k_suns.size())), k_suns.size() - 1)};
	const string_view sprite{k_suns[step]};
	if(brightness.sprite_ != sprite) {
		brightness.sprite_ = sprite;
		load_icon(brightness);
	}
	show(brightness, format("{}%", lround(*b * 100.f)), Level::Normal);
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
	music.cover_ = MusicParts::make_pill_cover(*context, music.root_);
	music.bars_ = Widgets::make_bars(*context, music.root_, Widgets::k_bars_compact,
		k_music_width - Widgets::bars_width(Widgets::k_bars_compact) * .5f, MusicParts::k_pill.bars_y_);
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
	context->set_pos(row, -floor(content * .5f), 0.f); // on a whole pixel, or thin bars and icons blur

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

void shape_dot(Dot& dot, const WmInfo::Workspace& ws, bool is_active, bool is_wanted, bool should_animate) {
	// Where nobody counts windows, a workspace that exists is one in use.
	const bool   is_occupied{WmInfo::has_window_counts() ? ws.window_count > 0 : ws.is_present};
	const float  size{is_wanted ? k_dot_wanted : is_occupied ? k_dot_occupied : k_dot_empty};
	const float  height{is_active ? k_capsule_height : size};
	const Color& color{is_active ? Panel::k_fill_hover : is_wanted ? Panel::k_accent : is_occupied ? k_occupied_color : k_empty_color};
	Widgets::move_to(*context, dot.slot_, Prop::W, is_active ? k_capsule_width : k_dot_slot, should_animate);
	Widgets::move_to(*context, dot.shape_, Prop::W, is_active ? k_capsule_width : size, should_animate);
	Widgets::move_to(*context, dot.shape_, Prop::H, height, should_animate);
	Widgets::move_to(*context, dot.shape_, Prop::Radius, height / 2.f, should_animate);
	constexpr array k_channels{Prop::ColorR, Prop::ColorG, Prop::ColorB, Prop::ColorA};
	for(size_t i{}; i < k_channels.size(); ++i)
		if(should_animate)
			fade(dot.shape_, k_channels[i], color[i]);
		else
			context->set_prop(dot.shape_, k_channels[i], color[i]);
	if(should_animate)
		fade(dot.number_, Prop::Opacity, is_active ? 1.f : 0.f);
	else
		context->set_opacity(dot.number_, is_active ? 1.f : 0.f);
	if(is_wanted && !exchange(dot.is_wanted_, true) && should_animate) {
		context->set_scale(dot.shape_, k_dot_wanted_start);
		context->animate(Object::SAnimDesc{.h_ = dot.shape_, .to_ = 1.f, .s_ = Springs::k_expand, .delay_ = 0.f, .p_ = Prop::Scale});
	}
	dot.is_wanted_ = is_wanted;
}

// Brings every dot into its shape, then slides the strip to the window around the active workspace and fades dots in and
// out at the viewport's edges.
void redraw_workspace_bar() {
	if(!context || !workspaces.root_)
		return;

	Workspaces&   ws{workspaces};
	const int32_t active{WmInfo::get_active_workspace()};
	const auto&   all{WmInfo::get_workspaces()};
	const auto    is_active = [active](size_t i) { return cmp_equal(i + 1, active); };

	// Workspaces 1 up to the highest one in use, so each keeps its place while lower ones come and go. While a
	// window manager is connected, at least `limit` dots are shown, empty ones as placeholders.
	const size_t limit{min<size_t>(Settings::get_settings().custom_workspaces_, all.size())};
	size_t       last{WmInfo::is_active() ? limit : 0};
	for(size_t i{}; i < all.size(); ++i)
		if(all[i].is_present || is_active(i))
			last = max(last, i + 1);

	// Past the limit, a window of `count` dots centered on the active workspace, kept inside 1 to last.
	const size_t count{min(last, limit)};
	const auto   center{static_cast<ptrdiff_t>(active) - 1 - static_cast<ptrdiff_t>(count / 2)};
	const auto   first{static_cast<size_t>(clamp<ptrdiff_t>(center, 0, static_cast<ptrdiff_t>(last - count)))};
	const auto   is_shown = [](size_t i, size_t from, size_t n) { return i >= from && i < from + n; };

	while(ws.dots_.size() > last) {
		context->destroy(ws.dots_.back().slot_);
		ws.dots_.pop_back();
	}
	while(ws.dots_.size() < last) {
		const size_t i{ws.dots_.size()};
		ws.dots_.push_back(make_dot(i));
		context->set_opacity(ws.dots_[i].slot_, ws.is_placed_ && is_shown(i, ws.first_, ws.count_) ? 1.f : 0.f);
	}
	for(size_t i{}; i < last; ++i) {
		shape_dot(ws.dots_[i], all[i], is_active(i), !is_active(i) && Attention::is_wanted(static_cast<int32_t>(i + 1)), ws.is_placed_);
		const float opacity{is_shown(i, first, count) ? 1.f : 0.f};
		if(ws.is_placed_)
			fade(ws.dots_[i].slot_, Prop::Opacity, opacity);
		else
			context->set_opacity(ws.dots_[i].slot_, opacity);
	}

	const float x{k_dot_bleed - static_cast<float>(first) * k_dot_pitch};
	if(!ws.is_placed_)
		context->set_prop(ws.strip_, Prop::X, x);
	else if(first != ws.first_)
		context->animate(Object::TAnimDesc{.h_ = ws.strip_, .to_ = x, .t_ = k_slide, .delay_ = 0.f, .p_ = Prop::X});
	ws.first_     = first;
	ws.count_     = count;
	ws.is_placed_ = true;

	// The capsule is wider; when there is one it is always inside the window.
	const bool  has_capsule{active >= 1 && is_shown(static_cast<size_t>(active - 1), first, count)};
	const float view_w{count > 0 ? static_cast<float>(count) * k_dot_pitch - k_dot_gap + 2.f * k_dot_bleed + (has_capsule ? k_capsule_width - k_dot_slot : 0.f) : 0.f};
	if(exchange(ws.view_w_, view_w) != view_w) {
		context->set_size(ws.root_, view_w, Widgets::k_page_height);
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
	const Color color{is_desktop ? k_desktop_color : Panel::k_primary};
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
	const bool is_in_bytes{Settings::get_settings().is_memory_in_bytes_ && SysInfo::Usage::get_used_memory() > 0};
	show(memory,
		is_in_bytes ? SysInfo::Usage::format_bytes(SysInfo::Usage::get_used_memory()) : string{SysInfo::Usage::get_memory_text()},
		busy_level(SysInfo::Usage::get_memory()));
	show_battery();
	show_weather();
	show_volume();
	show_brightness();
	show_clock();
}

// The volume and brightness keys and the charger show at once, however seldom the readings are updated.
void on_sysinfo(SysInfo::Update u) {
	if(!row || !(SysInfo::has_flag(u, SysInfo::Update::Volume) || SysInfo::has_flag(u, SysInfo::Update::Power) ||
				   SysInfo::has_flag(u, SysInfo::Update::Brightness)))
		return;
	if(!volume.group_ && !battery.group_ && !brightness.group_)
		return;
	show_volume();
	show_brightness();
	show_battery();
	relayout();
	Island::request_redraw(true);
}

// Half of the gap on either side belongs to an item.
bool is_on(const Item& item, float x) {
	if(!row || !item.group_)
		return false;
	const float margin{Settings::get_settings().custom_gap_ * .5f};
	const Frame area{context->get_absolute_frame(item.group_)};
	return x >= area.x_ - margin && x < area.x_ + area.width_ + margin;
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

				make_strip();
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
				clock_item.text_ = Widgets::make_text(ctx, row, font, Panel::k_primary);
				break;

			case Settings::CustomItem::Volume:
				volume = make_item(k_volume_waves.back());
				break;

			case Settings::CustomItem::Music:
				make_music();
				break;

			case Settings::CustomItem::Brightness:
				brightness = make_item(k_suns.back());
				break;
		}
	}

	plugins.start(ctx, row, font, Plugins::Place::Glance);

	show_all(); // Usage::start already took a sample
	// The caller reads the first width itself, so the callback is only set afterwards.
	relayout();
	on_resize = arg_on_resize;
	SysInfo::add_listener(on_sysinfo);
	schedule_tick(duration_cast<microseconds>(k_first_refresh));
}

void stop() {
	if(!row)
		return;
	Api::cancel_event(ticker);
	SysInfo::remove_listener(on_sysinfo);
	ticker    = {};
	on_resize = {};
	SysInfo::Usage::stop();
	Widgets::hold_spectrum(music.is_listening_, false);
	WmInfo::set_listener(nullptr);
	WmInfo::stop();
	plugins.stop();
	context->destroy(row);
	row        = {};
	cpu        = {};
	memory     = {};
	battery    = {};
	weather    = {};
	volume     = {};
	brightness = {};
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

void refresh_workspaces() {
	redraw_workspace_bar();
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

bool update_bars(bool is_active) {
	if(!music.root_)
		return false;
	Widgets::hold_spectrum(music.is_listening_, is_active);
	return Widgets::set_bars(*context, music.bars_, is_active);
}

bool has_music() {
	return static_cast<bool>(music.root_);
}

bool has_weather() {
	return weather.group_ && Weather::has_place();
}

void refresh_plugins() {
	if(row && plugins.refresh())
		relayout();
}

string get_plugin_at(float x) {
	return row ? plugins.get_at(x, Settings::get_settings().custom_gap_ * .5f) : string{};
}

bool is_on_brightness(float x) {
	return is_on(brightness, x);
}

optional<StateType> get_page_at(float x) {
	if(has_weather() && is_on(weather, x))
		return StateType::Weather;
	if(is_on(cpu, x) || is_on(memory, x))
		return StateType::Activity;
	if(is_on(volume, x))
		return StateType::Sound;
	if(is_on(brightness, x))
		return StateType::ControlCenter;
	return nullopt;
}

bool is_alive() {
	return static_cast<bool>(row);
}

float get_width() {
	return width;
}

}
