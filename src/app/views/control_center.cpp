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

#include "levels.hpp"
#include "app/inbox.hpp"
#include "sound_view.hpp"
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
constexpr float k_inbox_start{12.f};
constexpr float k_link_height{Panel::k_button + 2.f * k_link_padding};
constexpr float k_link_width{(Panel::k_content - Panel::k_gap) / 2.f};
constexpr float k_link_text{
	k_link_width - k_link_padding - Panel::k_button - 2.f * Panel::k_gap_small - Panel::k_chevron - k_link_end};

constexpr float k_sound_width{Panel::k_content - Panel::k_gap_small - Panel::k_button};
constexpr float k_output{20.f};

constexpr float k_battery_ring{3.f};
constexpr float k_bolt{10.f};
constexpr int   k_battery_low{20};

constexpr int  k_frames{30};
constexpr auto k_frame_time{16667us};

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

struct Nodes {
	Handle content_{};
	Handle header_{};
	Handle time_{},         date_{};
	Handle battery_ring_{}, battery_bolt_{}, battery_num_{};
	Handle weather_{},      weather_icon_{};
	Handle output_{};
	Handle inbox_{};

	array<Switch, k_switch_count> switches_{};
};

ControlCenter::Fonts                   fonts{};
ControlCenter::Callbacks               callbacks{};
Object::Context*                       context{};
Handle                                 root{};
Nodes                                  n{};
string                                 last_time{}, last_date{}, last_battery{};
bool                                   has_wifi{}, has_bt{}; // the switch does something

/// @brief What a capsule showed last. It stays when the page closes, and the next one opens with it: the services answer a
/// moment later, and the switches would turn on before the eyes of the user each time.
struct Link {
	bool   is_on{};
	bool   is_connected{};
	bool   has_answered{}; // since the page opened
	string text{};
};

Link wifi_link{}, bt_link{};
Timer::EventHandle                     next_tick{}, frame_timer{};

Switch& get(Id id) {
	return n.switches_[to_underlying(id)];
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

void show_link(Id id, const Link& link, bool should_animate) {
	if(get(id).is_on != link.is_on || !should_animate)
		set_switch(id, link.is_on, should_animate);
	context->text(get(id).label)
		.set_color(link.is_connected ? Panel::k_primary : Panel::k_secondary)
		.set_text(Widgets::elide(link.text, fonts.label_font, k_link_text));
}

void update_link(Id id, Link& link, bool is_on, string_view text, bool is_connected) {
	const bool is_first{!exchange(link.has_answered, true)};
	link.is_on        = is_on;
	link.is_connected = is_connected;
	link.text         = text;
	show_link(id, link, !is_first);
}

void update_wifi() {
	const Wifi::State st{Wifi::get_state()};
	if(st.is_loading)
		return;
	has_wifi = st.status != Wifi::Status::Unavailable;
	string_view text{};
	switch(st.status) {
		case Wifi::Status::Unavailable:
			text = "Not found";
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
	update_link(Id::Wifi, wifi_link, has_wifi && st.status != Wifi::Status::Off, text, st.status == Wifi::Status::Connected);
}

void on_wifi(Wifi::Update u) {
	if(!n.content_ || !Wifi::has_flag(u, Wifi::Update::State))
		return;
	update_wifi();
	Island::request_redraw(true);
}

void update_bt() {
	const Bluetooth::State st{Bluetooth::get_state()};
	if(st.is_loading)
		return;
	has_bt = st.status != Bluetooth::Status::Unavailable;
	string_view text{};
	bool        is_connected{};
	switch(st.status) {
		case Bluetooth::Status::Unavailable:
			text = "Not found";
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
	const bool is_on{(st.status == Bluetooth::Status::On) != st.is_switching}; // it shows where it is going
	if(st.is_switching) {
		text         = is_on ? "On" : "Off";
		is_connected = false;
	}
	update_link(Id::Bluetooth, bt_link, is_on, text, is_connected);
}

void on_bt(Bluetooth::Update u) {
	if(!n.content_ || !Bluetooth::has_flag(u, Bluetooth::Update::State | Bluetooth::Update::Devices))
		return;
	update_bt();
	Island::request_redraw(true);
}

void on_switch_click(const Object::Event& e) {
	const auto    id{static_cast<Id>(e.tag_)};
	Switch const& s{get(id)};
	switch(id) {
		case Id::Wifi:
			// The radio answers through on_wifi; nothing to show until it does.
			if(has_wifi)
				Wifi::set_enabled(!s.is_on);
			return;
		case Id::Bluetooth:
			if(has_bt)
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

// The button beside the volume shows where the sound goes.
void update_output() {
	auto kind{SysInfo::AudioKind::Speaker};
	for(const SysInfo::AudioDevice& d : SysInfo::get_audio_devices())
		if(d.is_default_ && d.role_ == SysInfo::DeviceRole::Output)
			kind = d.label_.kind_;
	Panel::upload(*context, n.output_, SoundView::get_icon(kind), k_output);
}

void update_header();

void on_sysinfo(SysInfo::Update u) {
	if(!n.content_)
		return;
	if(SysInfo::has_flag(u, SysInfo::Update::Power))
		update_header();
	if(SysInfo::has_flag(u, SysInfo::Update::Brightness))
		Levels::sync(Levels::Id::Display, true);
	if(SysInfo::has_flag(u, SysInfo::Update::Volume))
		Levels::sync(Levels::Id::Sound, true);
	if(SysInfo::has_flag(u, SysInfo::Update::Devices))
		update_output();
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
	show_link(Id::Wifi, wifi_link, false);
	show_link(Id::Bluetooth, bt_link, false);
	update_wifi();
	update_bt();
}

void build_sliders() {
	const Handle column{
		Panel::make_box(*context, n.content_, {.spacing_ = Panel::k_gap, .dir_ = Object::Direction::Column})};
	// Clickable so that a near miss between the bars does not reach the island and close the page.
	context->set_clickable(column, true);
	if(SysInfo::get_brightness())
		Levels::start(*context, column, Levels::Id::Display, Panel::k_content);
	const Handle row{Panel::make_box(*context, column, {.spacing_ = Panel::k_gap_small})};
	Levels::start(*context, row, Levels::Id::Sound, k_sound_width);
	n.output_ = Panel::make_image(*context,
		Panel::make_button(*context,
			row,
			{.width_ = Panel::k_button, .height_ = Panel::k_button},
			Panel::k_button / 2.f,
			Panel::Style::Filled,
			[](const Object::Event&) { callbacks.on_sound_clicked(); }),
		k_output);
	context->image(n.output_).set_tint(Panel::k_primary);
	update_output();
}

void build_inbox() {
	const Handle row{Panel::make_box(*context, n.content_, {.spacing_ = Panel::k_gap_small})};
	const Handle button{Panel::make_button(*context, row, {.width_ = k_sound_width, .height_ = Panel::k_button}, Panel::k_button / 2.f,
		Panel::Style::Filled, [](const Object::Event&) { callbacks.on_inbox_clicked(); })};
	context->set_layout(button,
		{.padding_ = {.left_ = k_inbox_start, .right_ = k_link_end}, .spacing_ = Panel::k_gap_small, .align_ = Object::Alignment::Center});
	Panel::make_icon(*context, button, "bell_on", k_gear, Panel::k_primary);
	const Handle text{Panel::make_box(*context, button, {})};
	context->set_size_mode(text, Object::Axis::Horizontal, Object::SizeMode::Grow);
	n.inbox_ = Widgets::make_text(*context, text, fonts.label_font, Panel::k_secondary);
	Panel::make_icon(*context, button, "chevron", Panel::k_chevron, Panel::k_tertiary);
	Panel::make_round_button(*context, row, "power", k_output, [](const Object::Event&) { callbacks.on_power_clicked(); });
	ControlCenter::refresh_inbox();
}

}

void ControlCenter::refresh_inbox() {
	if(!n.inbox_)
		return;
	const size_t count{Inbox::get_entries().size()};
	context->text(n.inbox_)
		.set_text(count == 0 ? "No notifications" : count == 1 ? "1 notification" : format("{} notifications", count))
		.set_color(count == 0 ? Panel::k_secondary : Panel::k_primary);
	Island::request_redraw(true);
}

float ControlCenter::get_height() {
	const float sliders{SysInfo::get_brightness() ? 2.f : 1.f};
	return 2.f * Panel::k_padding + Panel::k_button + Panel::k_gap + k_link_height + Panel::k_gap + Panel::k_button +
		sliders * (Panel::k_gap + Levels::k_height);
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
	build_inbox();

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
	next_tick    = {};
	frame_timer  = {};
	context->destroy(n.content_);
	context->clear_layout(root);
	Levels::stop();
	n            = {};
	release(last_time);
	release(last_date);
	release(last_battery);
	wifi_link.has_answered = bt_link.has_answered = false;
	has_wifi = has_bt = false;
}
