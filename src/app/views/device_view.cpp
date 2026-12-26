#include "app/views/device_view.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"
#include "backend/bluetooth/bluetooth.hpp"
#include "backend/devices/devices.hpp"
#include "backend/devices/queue.hpp"
#include "config/config.hpp"
#include "graphics/text.hpp"
#include "scene/animation.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

// The round ends hold the icon and the ring, each centered on its end's middle.
constexpr float  k_icon{32.f};
constexpr float  k_icon_start{.4f}; // it opens from this scale
constexpr float  k_gone{.4f};       // opacity of the icon of a device that left
constexpr float  k_ring{34.f};
constexpr float  k_ring_line{3.f};
constexpr float  k_text_x{DeviceView::k_radius + k_icon / 2.f + 10.f};
constexpr float  k_line{18.f};
constexpr float  k_lines_gap{1.f};
constexpr float  k_text_drift{8.f};
constexpr float  k_max_text{220.f};
constexpr float  k_min_width{200.f};
constexpr float  k_end_gap{24.f}; // after the text, without a ring
constexpr float  k_ring_gap{16.f};
constexpr float  k_text_delay{Timings::k_content_in_delay + 90.f};
constexpr float  k_ring_delay{k_text_delay + 80.f};
constexpr int    k_low_battery{20};

constexpr auto k_hold{2500ms};
constexpr auto k_hold_busy{1500ms}; // more are waiting
constexpr auto k_hold_gone{1400ms};
constexpr auto k_hold_gone_busy{1000ms};
constexpr auto k_pause{300ms}; // the pill comes to rest before it opens again
constexpr auto k_retry{500ms}; // while a finger holds the pill

Object::Context*         context{};
DeviceView::Fonts        fonts{};
Devices::Queue           waiting{};
optional<Devices::Alert> current{};
Handle                   content{};
Handle                   battery{};
float                    width{k_min_width};
float                    text_width{};
Timer::EventHandle       end_timer{};
Timer::EventHandle       next_timer{};

void show_next();

bool is_showing() {
	return static_cast<bool>(content);
}

void on_next_timer() {
	next_timer = {};
	// Also when one is still out: its time was up while a finger held the pill.
	if(!is_showing() || end_timer == Timer::EventHandle{})
		show_next();
}

void plan_next(microseconds after) {
	Api::cancel_event(next_timer);
	next_timer = Api::push_event(after, on_next_timer, 0.f);
}

// A panel, a HUD or a hidden island come first. on_rest() says when they are done.
void show_next() {
	if(waiting.is_empty())
		return;
	if(Island::get_island().is_hidden_) {
		waiting.clear();
		return;
	}
	if(Island::get_island().current_priority_ > Island::k_priority_sys_info || Island::get_state() == StateType::Osd)
		return;
	if(context->is_dragging()) {
		plan_next(k_retry);
		return;
	}
	current = waiting.pop();
	StateManager::avoid_fullscreen();
	StateManager::switch_state(StateType::Device);
}

void on_end() {
	end_timer = {};
	if(!is_showing() || Island::get_state() != StateType::Device)
		return;
	if(waiting.is_empty())
		StateManager::switch_state(StateManager::get_resting_state());
	else
		show_next();
}

void on_alert(const Devices::Alert& alert) {
	if(Island::get_state() == StateType::Bluetooth && alert.device_.bus_ == Devices::Bus::Bluetooth)
		return; // the open page shows it
	waiting.push(alert, steady_clock::now());
	if(!is_showing() && next_timer == Timer::EventHandle{})
		show_next();
}

Devices::Kind kind_of(Bluetooth::Kind kind) {
	switch(kind) {
		case Bluetooth::Kind::Headphones: return Devices::Kind::Headphones;
		case Bluetooth::Kind::Speaker: return Devices::Kind::Speaker;
		case Bluetooth::Kind::Keyboard: return Devices::Kind::Keyboard;
		case Bluetooth::Kind::Mouse: return Devices::Kind::Mouse;
		case Bluetooth::Kind::Gamepad: return Devices::Kind::Gamepad;
		case Bluetooth::Kind::Phone: return Devices::Kind::Phone;
		case Bluetooth::Kind::Computer:
		case Bluetooth::Kind::Other: break;
	}
	return Devices::Kind::Other;
}

// The user started it on the Bluetooth page and has left that since.
void on_pairing(Bluetooth::Pairing what, const Bluetooth::Device& device) {
	if(Island::get_state() == StateType::Bluetooth)
		return;
	if(what == Bluetooth::Pairing::Asks) {
		StateManager::show(StateType::Bluetooth);
		return;
	}
	on_alert({
		.device_ = {.id_ = format("pairing/{}", device.address), .bus_ = Devices::Bus::Bluetooth, .name_ = string{device.name}, .kind_ = kind_of(device.kind)},
		.note_   = device.is_paired ? "Paired, but not connected" : "Could not pair",
	});
}

Handle place_text(Handle parent, FontHandle font, const Color& color, string_view text, float y) {
	const Handle h{Widgets::make_text(*context, parent, font, color)};
	context->text(h).set_text(text);
	const Widgets::Ink ink{Widgets::get_ink(font, "H")}; // centered by its capitals, whatever else the name has
	context->set_pos(h, 0.f, round(y + (k_line - (ink.bottom_ - ink.top_)) / 2.f - ink.top_));
	return h;
}

void fade_in(Handle h, float delay) {
	context->set_opacity(h, 0.f);
	context->animate(Object::TAnimDesc{
		.h_ = h, .to_ = 1.f, .t_ = Timings::k_content_in, .delay_ = delay, .p_ = Prop::Opacity});
}

void build_battery(int percent, float delay) {
	const auto level{static_cast<float>(percent) / 100.f};
	battery = context->create_group(content,
		{.x_ = width - DeviceView::k_radius - k_ring / 2.f, .y_ = (DeviceView::k_height - k_ring) / 2.f, .width_ = k_ring, .height_ = k_ring});
	const Handle ring{context->create_ring(battery,
		Object::RingDesc{
			.frame_     = {0.f, 0.f, k_ring, k_ring},
			.color_     = percent <= k_low_battery ? Panel::k_red : Panel::k_green,
			.track_     = Panel::k_fill_hover,
			.progress_  = 0.f,
			.thickness_ = k_ring_line,
		})};
	const string text{to_string(percent)};
	const Handle number{Widgets::make_text(*context, battery, fonts.caption_, Panel::k_primary)};
	context->text(number).set_text(text);
	const Widgets::Ink ink{Widgets::get_ink(fonts.caption_, "0")};
	context->set_pos(number,
		(k_ring - Text::draw(text, fonts.caption_).advance_x_) / 2.f,
		round(k_ring / 2.f - (ink.top_ + ink.bottom_) / 2.f));
	fade_in(battery, delay);
	context->animate(Object::TAnimDesc{
		.h_ = ring, .to_ = level, .t_ = Timings::k_gentle, .delay_ = delay, .p_ = Prop::Progress});
}

float get_width_for(float text_width, bool has_battery) {
	const float end{has_battery ? k_ring_gap + k_ring / 2.f + DeviceView::k_radius : k_end_gap};
	return max(k_min_width, ceil(k_text_x + text_width + end));
}

void build(Handle bg) {
	const Devices::Device& device{current->device_};
	const bool             is_connected{current->is_connected_};
	const string           name{Widgets::elide(device.name_, fonts.title_, k_max_text)};
	const string_view      state{!current->note_.empty() ? string_view{current->note_} : is_connected ? "Connected" : "Disconnected"};
	text_width = max(Text::draw(name, fonts.title_).advance_x_, Text::draw(state, fonts.body_).advance_x_);
	const bool  has_battery{is_connected && device.battery_.has_value()};
	width = get_width_for(text_width, has_battery);

	content = context->create_group(bg, {.width_ = width, .height_ = DeviceView::k_height});

	const float  middle{DeviceView::k_radius - k_icon / 2.f};
	const Handle icon{Panel::make_image(*context, content, k_icon)};
	Panel::upload(*context, icon, format("device-icons/{}", Devices::get_name(device.kind_)), k_icon);
	context->set_pos(icon, middle, middle);
	if(is_connected) {
		context->set_scale(icon, k_icon_start);
		context->animate(Object::SAnimDesc{
			.h_ = icon, .to_ = 1.f, .s_ = Springs::k_expand, .delay_ = Timings::k_content_in_delay, .p_ = Prop::Scale});
	} else {
		context->animate(Object::TAnimDesc{
			.h_ = icon, .to_ = k_gone, .t_ = Timings::k_gentle, .delay_ = k_text_delay, .p_ = Prop::Opacity});
	}

	const Handle text{context->create_group(
		content, {.x_ = k_text_x - k_text_drift, .y_ = 0.f, .width_ = text_width, .height_ = DeviceView::k_height})};
	const float  top{(DeviceView::k_height - 2.f * k_line - k_lines_gap) / 2.f};
	place_text(text, fonts.title_, Panel::k_primary, name, top);
	place_text(text, fonts.body_, Panel::k_secondary, state, top + k_line + k_lines_gap);
	fade_in(text, k_text_delay);
	context->animate(Object::SAnimDesc{
		.h_ = text, .to_ = k_text_x, .s_ = Springs::k_smooth, .delay_ = k_text_delay, .p_ = Prop::X});

	if(has_battery)
		build_battery(*device.battery_, k_ring_delay);
}

// The level often comes a second after the device.
void on_battery(string_view id, uint8_t percent) {
	waiting.set_battery(id, percent);
	if(!is_showing() || !current || !current->is_connected_ || current->device_.id_ != id)
		return;
	const bool had_battery{current->device_.battery_.has_value()};
	current->device_.battery_ = percent;
	if(had_battery) {
		context->destroy(battery);
		battery = {};
	} else {
		width = max(width, get_width_for(text_width, true));
		context->set_size(content, width, DeviceView::k_height);
		StateManager::refresh_size();
	}
	build_battery(percent, 0.f);
	Island::request_redraw(true);
}

Devices::Options read_options() {
	const Config::AnglandConfig& config{Config::get_config()};
	Devices::Options             options{.is_on_ = config.device_alerts, .icons_ = {}, .files_ = {}};
	for(const Config::DeviceIcon& choice : config.device_icons)
		if(const auto kind{Devices::find_kind(choice.icon)})
			options.icons_.insert_or_assign(choice.device, *kind);
	options.files_ = {(Config::get_path().parent_path() / Devices::k_file_name).string(),
		format("{}/{}", ANGLAND_RESOURCE_DIR, Devices::k_file_name)};
	return options;
}

}

namespace DeviceView {

void init(Object::Context& ctx, const Fonts& arg_fonts) {
	context = &ctx;
	fonts   = arg_fonts;
	Bluetooth::set_pairing_listener(on_pairing);
	Devices::init({.on_alert_ = on_alert, .on_battery_ = on_battery}, read_options());
}

void apply_config() {
	Devices::apply(read_options());
}

void shutdown() {
	Bluetooth::set_pairing_listener(nullptr);
	Devices::shutdown();
	Api::cancel_event(next_timer);
	next_timer = {};
	waiting.clear();
	stop();
}

void start(Handle bg) {
	stop();
	if(!bg || !current)
		return;
	context->clear_layout(bg);
	build(bg);
	const bool is_busy{!waiting.is_empty()};
	const auto hold{current->is_connected_ || !current->note_.empty() ? (is_busy ? k_hold_busy : k_hold) : (is_busy ? k_hold_gone_busy : k_hold_gone)};
	end_timer = Api::push_event(hold, on_end, 0.f);
}

void stop() {
	Api::cancel_event(end_timer);
	end_timer = {};
	if(content)
		context->destroy(content);
	content = {};
	battery = {};
}

void on_rest() {
	if(waiting.is_empty())
		return;
	waiting.drop_old(steady_clock::now());
	plan_next(k_pause);
}

uint32_t get_width() {
	return static_cast<uint32_t>(width);
}

bool is_bluetooth() {
	return current && current->device_.bus_ == Devices::Bus::Bluetooth;
}

}
