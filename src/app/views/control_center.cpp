#include "control_center.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "slider.hpp"
#include "widgets.hpp"
#include "app/API.hpp"
#include "app/island.hpp"
#include "app/modes.hpp"
#include "app/weather.hpp"
#include "backend/timer.hpp"
#include "backend/bluetooth/bluetooth.hpp"
#include "backend/sysinfo/sysinfo.hpp"
#include "backend/wifi/wifi.hpp"
#include "utils/memory.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

// Everything is a circle or a capsule on one line of buttons, one of links and one per slider.
constexpr float k_glyph{22.f};
constexpr float k_gear{18.f};
constexpr float k_date_padding{16.f};

constexpr float k_link_padding{Panel::k_gap_small};
constexpr float k_link_end{16.f};
constexpr float k_link_height{Panel::k_button + 2.f * k_link_padding};
constexpr float k_link_width{(Panel::k_content - Panel::k_gap) / 2.f};
constexpr float k_link_text{
	k_link_width - k_link_padding - Panel::k_button - 2.f * Panel::k_gap_small - Panel::k_chevron - k_link_end};

constexpr float k_slider_height{Panel::k_button};
constexpr float k_min_brightness{.01f};

constexpr float k_battery_ring{3.f};
constexpr float k_bolt{10.f};
constexpr int   k_battery_low{20};

constexpr int  k_frames{30};
constexpr auto k_frame_time{16667us};
constexpr auto k_settle_time{300ms};

enum class Id : uint8_t {
	Wifi,
	Bluetooth,
	Mute,
	Night,
};

constexpr size_t k_switch_count{4};

struct Switch {
	Handle      bg{}, icon{}, label{};
	string_view glyph;
	bool        is_on{};
	bool        is_glyph_on{}; // what the glyph shows; a muted bell is the slashed one
	int         frame{-1};     // -1 at rest
};

enum class SliderId : uint8_t {
	Display,
	Sound,
};

constexpr size_t k_slider_count{2};

enum class Glyph : uint8_t {
	L25,
	L50,
	L75,
	L100,
	Muted,
};

struct Nodes {
	Handle content_{};
	Handle header_{};
	Handle time_{},         date_{};
	Handle battery_ring_{}, battery_bolt_{}, battery_num_{};
	Handle weather_{},      weather_icon_{};

	array<Switch, k_switch_count> switches_{};
};

ControlCenter::Fonts                   fonts{};
ControlCenter::Callbacks               callbacks{};
Object::Context*                       context{};
Handle                                 root{};
Nodes                                  n{};
array<Slider, k_slider_count>          sliders{};
array<optional<Glyph>, k_slider_count> shown_glyphs{};
string                                 last_time{}, last_date{}, last_battery{}, last_ssid{}, last_bt{};
optional<Wifi::Status>                 shown_wifi{};
optional<Bluetooth::Status>            shown_bt{};
Timer::EventHandle                     next_tick{}, frame_timer{}, settle_timer{};

Switch& get(Id id) {
	return n.switches_[to_underlying(id)];
}

Slider& get(SliderId id) {
	return sliders[to_underlying(id)];
}

string format_date() {
	const auto local{current_zone()->to_local(system_clock::now())};
	return format("{:%a, %b %d}", local);
}

void set_cached(Handle h, string& cache, string s) {
	if(s == cache)
		return;
	cache = std::move(s);
	context->text(h).set_text(cache);
}

using Utils::release;

bool load_glyph(const Switch& s, string_view state, int frames) {
	return Panel::upload(*context, s.icon, format("glyph-icons/{}_{}", s.glyph, state), k_glyph, frames);
}

void rest_glyph(Switch& s) {
	s.frame = -1;
	if(load_glyph(s, s.is_glyph_on ? "on" : "off", 1))
		context->image(s.icon).set_uv({});
}

void show_frame(const Switch& s) {
	constexpr float k_width{1.f / k_frames};
	context->image(s.icon).set_uv({.u0_ = static_cast<float>(s.frame) * k_width,
	                               .v0_ = 0.f,
	                               .u1_ = static_cast<float>(s.frame + 1) * k_width,
	                               .v1_ = 1.f,});
}

void on_frame() {
	frame_timer = {};
	bool is_playing{};
	for(Switch& s : n.switches_) {
		if(s.frame < 0)
			continue;
		if(++s.frame < k_frames) {
			show_frame(s);
			is_playing = true;
		} else {
			rest_glyph(s);
		}
	}
	if(is_playing)
		frame_timer = Api::push_event(k_frame_time, on_frame, 0.f);
	Island::request_redraw(true);
}

void play_glyph(Switch& s, bool is_glyph_on) {
	if(s.is_glyph_on == is_glyph_on)
		return;
	s.is_glyph_on = is_glyph_on;
	if(!load_glyph(s, is_glyph_on ? "turn_on" : "turn_off", k_frames)) {
		rest_glyph(s);
		return;
	}
	s.frame = 0;
	show_frame(s);
	if(!Timer::is_pending(frame_timer))
		frame_timer = Api::push_event(k_frame_time, on_frame, 0.f);
}

void set_switch(Id id, bool is_on, bool should_animate) {
	Switch& s{get(id)};
	s.is_on = is_on;
	Panel::set_on(*context, s.bg, is_on, should_animate);
	const bool is_glyph_on{id == Id::Mute ? !is_on : is_on};
	if(should_animate) {
		play_glyph(s, is_glyph_on);
	} else {
		s.is_glyph_on = is_glyph_on;
		rest_glyph(s);
	}
}

void set_label(Id id, string& cache, string_view text, bool is_connected) {
	const Handle label{get(id).label};
	context->text(label).set_color(is_connected ? Panel::k_primary : Panel::k_secondary);
	if(text == cache)
		return;
	cache = text;
	context->text(label).set_text(Widgets::elide(text, fonts.label_font, k_link_text));
}

void update_wifi(bool should_animate) {
	const Wifi::State st{Wifi::get_state()};
	if(shown_wifi != st.status) {
		shown_wifi = st.status;
		set_switch(Id::Wifi, st.status != Wifi::Status::Unavailable && st.status != Wifi::Status::Off, should_animate);
	}
	string_view text{};
	switch(st.status) {
		case Wifi::Status::Unavailable:
			text = "Unavailable";
			break;
		case Wifi::Status::Off:
			text = "Off";
			break;
		case Wifi::Status::Disconnected:
			text = "On";
			break;
		case Wifi::Status::Connecting:
		case Wifi::Status::Connected:
			text = st.ssid;
			break;
	}
	set_label(Id::Wifi, last_ssid, text, st.status == Wifi::Status::Connected);
}

void on_wifi(Wifi::Update u) {
	if(!n.content_ || !Wifi::has_flag(u, Wifi::Update::State))
		return;
	update_wifi(true);
	Island::request_redraw(true);
}

void update_bt(bool should_animate) {
	const Bluetooth::State st{Bluetooth::get_state()};
	if(shown_bt != st.status) {
		shown_bt = st.status;
		set_switch(Id::Bluetooth, st.status == Bluetooth::Status::On, should_animate);
	}
	string_view text{};
	bool        is_connected{};
	switch(st.status) {
		case Bluetooth::Status::Unavailable:
			text = "Unavailable";
			break;
		case Bluetooth::Status::Off:
			text = "Off";
			break;
		case Bluetooth::Status::On: {
			const span<const Bluetooth::Device> devices{Bluetooth::get_devices()};
			is_connected = !devices.empty() && devices.front().is_connected;
			text         = is_connected ? string_view{devices.front().name} : "On";
			break;
		}
	}
	set_label(Id::Bluetooth, last_bt, text, is_connected);
}

void on_bt(Bluetooth::Update u) {
	if(!n.content_ || !Bluetooth::has_flag(u, Bluetooth::Update::State | Bluetooth::Update::Devices))
		return;
	update_bt(true);
	Island::request_redraw(true);
}

void on_switch_click(const Object::Event& e) {
	const auto    id{static_cast<Id>(e.tag_)};
	Switch const& s{get(id)};
	switch(id) {
		case Id::Wifi:
			// The radio answers through on_wifi; nothing to show until it does.
			if(shown_wifi != Wifi::Status::Unavailable)
				Wifi::set_enabled(!s.is_on);
			return;
		case Id::Bluetooth:
			if(shown_bt != Bluetooth::Status::Unavailable)
				Bluetooth::set_enabled(!s.is_on);
			return;
		case Id::Mute:
			Modes::set_silent(!s.is_on);
			set_switch(id, Modes::is_silent(), true);
			break;
		case Id::Night:
			Modes::set_night(!s.is_on);
			set_switch(id, Modes::is_night(), true);
			break;
	}
	Island::request_redraw(true);
}

void on_link_click(const Object::Event& e) {
	const auto cb{static_cast<Id>(e.tag_) == Id::Wifi ? callbacks.on_wifi_clicked : callbacks.on_bt_clicked};
	if(cb)
		cb();
}

void make_switch(Handle parent, Id id, string_view glyph) {
	Switch& s{get(id)};
	s.glyph = glyph;
	s.bg    = Panel::make_button(*context,
		parent,
		{.width_ = Panel::k_button, .height_ = Panel::k_button},
		Panel::k_button / 2.f,
		Panel::Style::Filled,
		on_switch_click,
		to_underlying(id));
	s.icon = Panel::make_image(*context, s.bg, k_glyph);
}

// The circle switches the radio; the rest of the capsule names the connection and opens its page.
void make_link(Handle parent, Id id, string_view glyph) {
	const Handle link{Panel::make_button(*context,
		parent,
		{.width_ = k_link_width, .height_ = k_link_height},
		k_link_height / 2.f,
		Panel::Style::Filled,
		on_link_click,
		to_underlying(id))};
	context->set_layout(link,
		{.padding_ = {.left_ = k_link_padding, .right_ = k_link_end},
		 .spacing_ = Panel::k_gap_small,
		 .align_   = Object::Alignment::Center});
	make_switch(link, id, glyph);

	const Handle text{Panel::make_box(*context, link, {})};
	context->set_size_mode(text, Object::Axis::Horizontal, Object::SizeMode::Grow);
	get(id).label = Widgets::make_text(*context, text, fonts.label_font, Panel::k_secondary);
	Panel::make_icon(*context, link, "chevron", Panel::k_chevron, Panel::k_tertiary);
}

Glyph glyph_of(SliderId id, float level, bool is_muted) {
	if(id == SliderId::Sound && (is_muted || lround(level * 100.f) == 0))
		return Glyph::Muted;
	return static_cast<Glyph>(clamp(static_cast<int>(ceil(level * 4.f - 1e-3f)), 1, 4) - 1);
}

void show_glyph(SliderId id, Glyph glyph) {
	// The drawings sit below the middle of their 64px cells.
	constexpr float k_volume_center{35.5f / 64.f};
	constexpr float k_brightness_center{38.f / 64.f};
	if(auto& shown{shown_glyphs[to_underlying(id)]}; exchange(shown, glyph) == glyph)
		return;
	const int step{(to_underlying(glyph) + 1) * 25};
	if(glyph == Glyph::Muted)
		get(id).set_glyph("volume-icons/mute/volume-mute", k_frames, k_volume_center);
	else if(id == SliderId::Sound)
		get(id).set_glyph(format("volume-icons/static/volume-{}", step), 1, k_volume_center);
	else
		get(id).set_glyph(format("brightness-icons/static/brightness-{}", step), 1, k_brightness_center);
}

void sync_slider(SliderId id, bool should_animate) {
	Slider& s{get(id)};
	if(!s.is_started() || s.is_held() || Timer::is_pending(settle_timer))
		return;
	if(id == SliderId::Sound) {
		const auto v{SysInfo::get_volume()};
		s.set_enabled(v.has_value());
		s.set_level(v ? v->level_ : 0.f, should_animate);
		s.set_dimmed(v && v->is_muted_);
		show_glyph(id, glyph_of(id, v ? v->level_ : 0.f, v && v->is_muted_));
	} else if(const auto b{SysInfo::get_brightness()}) {
		s.set_level(*b, should_animate);
		show_glyph(id, glyph_of(id, *b, false));
	}
}

void on_settled() {
	settle_timer = {};
	sync_slider(SliderId::Display, true);
	sync_slider(SliderId::Sound, true);
	Island::request_redraw(true);
}

// The system answers a moment later, with values the user has already moved on from.
void restart_settle() {
	Api::cancel_event(settle_timer);
	settle_timer = Api::push_event(k_settle_time, on_settled, 0.f);
}

void on_volume(float level) {
	SysInfo::set_volume(level); // above zero it also unmutes
	if(level > 0.f)
		get(SliderId::Sound).set_dimmed(false);
	show_glyph(SliderId::Sound, glyph_of(SliderId::Sound, level, false));
	restart_settle();
}

void on_brightness(float level) {
	SysInfo::set_brightness(level);
	show_glyph(SliderId::Display, glyph_of(SliderId::Display, level, false));
	restart_settle();
}

void on_sysinfo(SysInfo::Update u) {
	if(!n.content_)
		return;
	if(SysInfo::has_flag(u, SysInfo::Update::Brightness))
		sync_slider(SliderId::Display, true);
	if(SysInfo::has_flag(u, SysInfo::Update::Volume))
		sync_slider(SliderId::Sound, true);
	Island::request_redraw(true);
}

void update_header() {
	set_cached(n.time_, last_time, Widgets::format_time());
	set_cached(n.date_, last_date, format_date());
	const auto p{SysInfo::get_power()};
	const bool has_battery{p && p->battery_};
	context->set_visible(n.battery_ring_, has_battery);
	if(!has_battery)
		return;
	const int percent{*p->battery_};
	set_cached(n.battery_num_, last_battery, format("{}", percent));
	context->set_visible(n.battery_bolt_, p->is_plugged_);
	context->ring(n.battery_ring_)
		.set_progress(static_cast<float>(percent) / 100.f)
		.set_color(p->is_plugged_ ? Panel::k_green : percent <= k_battery_low ? Panel::k_red : Panel::k_primary);
}

void on_tick() {
	next_tick = {};
	if(!n.header_)
		return;
	update_header();
	const auto now{system_clock::now()};
	next_tick = Api::push_event(duration_cast<microseconds>(floor<minutes>(now) + minutes{1} - now), on_tick, 0);
}

void build_header() {
	n.header_ = Panel::make_box(*context, n.content_, {.justify_ = Object::Justify::SpaceBetween});
	context->set_size_mode(n.header_, Object::Axis::Horizontal, Object::SizeMode::Grow);

	const Handle left{Panel::make_box(*context, n.header_, {.spacing_ = Panel::k_gap_small})};
	const Handle date{Panel::make_button(*context,
		left,
		{.height_ = Panel::k_button},
		Panel::k_button / 2.f,
		Panel::Style::Filled,
		[](const Object::Event&) { callbacks.on_date_clicked(); })};
	context->set_layout(date,
		{.padding_ = Object::Insets::xy(k_date_padding, 0.f),
		 .dir_     = Object::Direction::Column,
		 .justify_ = Object::Justify::Center});
	context->set_size_mode(date, Object::Axis::Horizontal, Object::SizeMode::Fit);
	n.time_ = Widgets::make_text(*context, date, fonts.major_font, Panel::k_primary);
	n.date_ = Widgets::make_text(*context, date, fonts.caption_font, Panel::k_secondary);

	n.weather_ = Panel::make_button(*context,
		left,
		{.width_ = Panel::k_button, .height_ = Panel::k_button},
		Panel::k_button / 2.f,
		Panel::Style::Filled,
		[](const Object::Event&) { callbacks.on_weather_clicked(); });
	n.weather_icon_ = Panel::make_image(*context, n.weather_, k_glyph);
	ControlCenter::refresh_weather();

	const Handle right{Panel::make_box(*context, n.header_, {.spacing_ = Panel::k_gap_small})};
	n.battery_ring_ = context->create_ring(right,
		{.frame_     = {.width_ = Panel::k_button, .height_ = Panel::k_button},
		 .track_     = Panel::k_fill_hover,
		 .thickness_ = k_battery_ring});
	context->set_layout(n.battery_ring_,
		{.dir_     = Object::Direction::Column,
		 .align_   = Object::Alignment::Center,
		 .justify_ = Object::Justify::Center});
	n.battery_bolt_ = Panel::make_icon(*context, n.battery_ring_, "bolt", k_bolt, Panel::k_green);
	n.battery_num_  = Widgets::make_text(*context, n.battery_ring_, fonts.caption_font, Panel::k_primary);

	make_switch(right, Id::Mute, "bell");
	set_switch(Id::Mute, Modes::is_silent(), false);
	if(Modes::has_night()) {
		make_switch(right, Id::Night, "moon");
		set_switch(Id::Night, Modes::is_night(), false);
	}
	Panel::make_round_button(*context, right, "gear", k_gear, [](const Object::Event&) { callbacks.on_settings_clicked(); });
}

void build_links() {
	const Handle row{Panel::make_box(*context, n.content_, {.spacing_ = Panel::k_gap})};
	make_link(row, Id::Wifi, "wifi");
	make_link(row, Id::Bluetooth, "bt");
	update_wifi(false);
	update_bt(false);
}

void build_sliders() {
	const Handle column{
		Panel::make_box(*context, n.content_, {.spacing_ = Panel::k_gap, .dir_ = Object::Direction::Column})};
	// Clickable so that a near miss between the bars does not reach the island and close the page.
	context->set_clickable(column, true);
	const Slider::Desc desc{.width_ = Panel::k_content, .height_ = k_slider_height, .on_release_ = restart_settle};
	if(SysInfo::get_brightness()) {
		Slider::Desc display{desc};
		display.min_       = k_min_brightness;
		display.on_change_ = on_brightness;
		get(SliderId::Display).start(*context, column, display);
		sync_slider(SliderId::Display, false);
	}
	Slider::Desc sound{desc};
	sound.on_change_ = on_volume;
	get(SliderId::Sound).start(*context, column, sound);
	sync_slider(SliderId::Sound, false);
}

}

float ControlCenter::get_height() {
	const float sliders{SysInfo::get_brightness() ? 2.f : 1.f};
	return 2.f * Panel::k_padding + Panel::k_button + Panel::k_gap + k_link_height +
		sliders * (Panel::k_gap + k_slider_height);
}

void ControlCenter::start(Object::Context& ctx, Handle page, Fonts arg_fonts, Callbacks arg_callbacks) {
	context   = &ctx;
	root      = page;
	fonts     = arg_fonts;
	callbacks = arg_callbacks;

	Wifi::start();
	Wifi::set_listener(on_wifi);
	Bluetooth::start();
	Bluetooth::set_listener(on_bt);
	SysInfo::add_listener(on_sysinfo);

	n.content_ = ctx.create_group(page);
	ctx.set_layout(page, {});
	ctx.set_layout(n.content_,
		{.padding_ = Object::Insets::all(Panel::k_padding),
		 .spacing_ = Panel::k_gap,
		 .dir_     = Object::Direction::Column,
		 .align_   = Object::Alignment::Center});
	ctx.set_size_mode(n.content_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	ctx.set_size_mode(n.content_, Object::Axis::Vertical, Object::SizeMode::Grow);

	build_header();
	build_links();
	build_sliders();

	on_tick();
}

void ControlCenter::refresh_weather() {
	if(!n.weather_)
		return;
	const OpenMeteo::Forecast* const forecast{Weather::get_forecast()};
	context->set_visible(n.weather_, forecast != nullptr);
	if(!forecast)
		return;
	Panel::upload(*context,
		n.weather_icon_,
		format("weather-icons/{}", OpenMeteo::get_icon(forecast->code_, forecast->is_day_)),
		k_glyph);
	Island::request_redraw(true);
}

void ControlCenter::stop() {
	if(!n.content_)
		return;
	Wifi::set_listener(nullptr);
	Wifi::stop();
	Bluetooth::set_listener(nullptr);
	Bluetooth::stop();
	SysInfo::remove_listener(on_sysinfo);
	SysInfo::release_controls();
	Api::cancel_event(next_tick);
	Api::cancel_event(frame_timer);
	Api::cancel_event(settle_timer);
	next_tick    = {};
	frame_timer  = {};
	settle_timer = {};
	context->destroy(n.content_);
	context->clear_layout(root);
	for(Slider& s : sliders)
		s.stop();
	shown_glyphs = {};
	n            = {};
	release(last_time);
	release(last_date);
	release(last_battery);
	release(last_ssid);
	release(last_bt);
	shown_wifi.reset();
	shown_bt.reset();
}
