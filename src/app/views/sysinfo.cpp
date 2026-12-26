#include "app/views/sysinfo.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "backend/sysinfo/sysinfo.hpp"
#include "app/API.hpp"
#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"
#include "graphics/image.hpp"
#include "graphics/renderer.hpp"
#include "scene/animation.hpp"

using namespace std;
using namespace std::chrono;

namespace {

enum class Kind : uint8_t {
	Volume,
	Brightness,
	Power,
};

enum class Level : uint8_t {
	L25,
	L50,
	L75,
	L100,
	Muted,
};

constexpr uint32_t k_progress_w{212}; // about as wide as the clock, so the pill hardly moves
constexpr uint32_t k_icon_w{140}; // icon-only split, as in the QML island
constexpr float    k_height{38.f};
constexpr float    k_icon{36.f};
constexpr float    k_bar_height{6.f};
constexpr float    k_pad{18.f};
constexpr float    k_bar_gap{10.f};

// Where the drawing sits in its 64px cell.
struct Art {
	float left_{};
	float right_{};
	float center_y_{};
};

struct Sprites {
	string_view dir_{};
	string_view name_{};
	int         step_end_{}; // transitions are settled from this frame on
	Art         art_{};
};

constexpr Sprites k_volume{"volume-icons", "volume", 19, {7.f / 64.f, 61.f / 64.f, 35.5f / 64.f}};
constexpr Sprites k_brightness{"brightness-icons", "brightness", 26, {3.f / 64.f, 62.f / 64.f, 38.f / 64.f}};
constexpr Art     k_battery_art{6.f / 64.f, 59.f / 64.f, 32.f / 64.f};

constexpr int   k_frames{30};
constexpr int   k_mute_end{21};
constexpr array k_mute_starts{10, 7, 4, 0}; // where only the waves of this level are left
constexpr int   k_plug_end{18};
constexpr int   k_unplug_end{15};
constexpr auto k_frame_time{16667us};
constexpr auto k_hide_after{1250ms};

constexpr float k_scroll_range{300.f}; // scroll distance from silent to full, as on the sliders: 5 % a notch
constexpr auto  k_scroll_memory{400ms};
constexpr float k_min_brightness{.01f}; // as the slider

const Color k_track{1.f, 1.f, 1.f, .16f};
const Color k_bar_muted{1.f, 1.f, 1.f, .4f}; // as the sliders

struct Clip {
	Object::Handle node_{};
	string         strip_{}; // loaded sprite, so replaying it (loops) skips the decode
	int            frame_{};
	int            end_{};
	int            step_{1};
	bool           is_active_{};
};

// One opening of the OSD; stop() resets it as a whole. Timer callbacks carry no context,
// so this has to live at file scope.
struct Osd {
	Object::Handle     content_{}, bar_{};
	Clip               icon_{};
	Level              shown_{};
	bool               is_shown_plugged_{};
	Timer::EventHandle hide_timer_{}, frame_timer_{};
};

Osd                osd{};
Kind               kind{};
StateType          previous{StateType::Clock};

// Where scrolling has taken the level. The system answers later than the next notch comes.
float                    scrolled_level{};
Kind                     scrolled_kind{};
steady_clock::time_point scrolled_at{};

optional<SysInfo::Volume> last_volume{};
optional<float>           last_brightness{};
optional<SysInfo::Power>  last_power{};

Object::Context* context{};

void (*switch_state)(StateType){};

bool is_open() {
	return static_cast<bool>(osd.content_);
}

const Sprites& get_sprites() {
	return kind == Kind::Brightness ? k_brightness : k_volume;
}

Level quarter(float v) {
	return static_cast<Level>(clamp(static_cast<int>(ceil(v * 4.f - 1e-3f)), 1, 4) - 1);
}

Level level_of(const SysInfo::Volume& v) {
	return v.is_muted_ ? Level::Muted : quarter(v.level_);
}

Level get_target() {
	if(kind == Kind::Brightness) {
		const auto b{SysInfo::get_brightness()};
		return b ? quarter(*b) : Level::L100;
	}
	const auto v{SysInfo::get_volume()};
	return v ? level_of(*v) : Level::L100;
}

int percent_of(Level l) {
	return (to_underlying(l) + 1) * 25;
}

bool is_plugged() {
	const auto p{SysInfo::get_power()};
	return p && p->is_plugged_;
}

bool is_charging() {
	const auto p{SysInfo::get_power()};
	return p && p->is_plugged_ && p->status_ == SysInfo::Charge::Charging;
}

// ---- Sprites ----------------------------------------------------------------

bool load(Clip& c, const string& sprite, int frames) {
	if(c.strip_ == sprite)
		return true;
	const float scale{Renderer::get_text_scale()};
	const int   side{max(1, static_cast<int>(lround(k_icon * scale)))};
	const auto  path{format("{}/{}", ANGLAND_RESOURCE_DIR, sprite)};
	auto        px{Image::load_strip(path.c_str(), frames, side)};
	if(!px) {
		c.strip_.clear();
		return false;
	}
	context->image(c.node_).set_pixels(px->width_, px->height_, px->format_, px->data_, scale);
	c.strip_ = sprite;
	return true;
}

void show_frame(const Clip& c) {
	constexpr float k_frame_width{1.f / k_frames};
	context->image(c.node_).set_uv({.u0_ = static_cast<float>(c.frame_) * k_frame_width,
	                                .v0_ = 0.f,
	                                .u1_ = static_cast<float>(c.frame_ + 1) * k_frame_width,
	                                .v1_ = 1.f});
}

void on_frame();

void schedule_frame() {
	if(!Timer::is_pending(osd.frame_timer_))
		osd.frame_timer_ = Api::push_event(k_frame_time, on_frame, 0.f);
}

void play(Clip& c, const string& sprite, int from, int to) {
	c.is_active_ = load(c, sprite, k_frames);
	if(!c.is_active_)
		return;
	c.frame_ = from;
	c.end_   = to;
	c.step_  = to >= from ? 1 : -1;
	show_frame(c);
	schedule_frame();
}

void rest(const string& sprite) {
	osd.icon_.is_active_ = false;
	if(load(osd.icon_, sprite, 1))
		context->image(osd.icon_.node_).set_uv({});
}

void rest_muted() {
	osd.icon_.is_active_ = false;
	if(load(osd.icon_, format("{}/mute/volume-mute.png", k_volume.dir_), k_frames)) {
		osd.icon_.frame_ = k_frames - 1;
		show_frame(osd.icon_);
	}
}

// One clip per call; adjacent levels only, so 25 -> 100 plays three steps.
void step_level() {
	const Sprites& s{get_sprites()};
	const Level    want{get_target()};
	const string   mute{format("{}/mute/volume-mute.png", s.dir_)};
	if(osd.shown_ == want) {
		if(want == Level::Muted)
			rest_muted();
		else
			rest(format("{}/static/{}-{}.png", s.dir_, s.name_, percent_of(want)));
		return;
	}
	if(want == Level::Muted) {
		const int from{k_mute_starts[to_underlying(osd.shown_)]};
		osd.shown_ = Level::Muted;
		play(osd.icon_, mute, from, k_mute_end);
		return;
	}
	if(osd.shown_ == Level::Muted) {
		osd.shown_ = want;
		play(osd.icon_, mute, k_mute_end, k_mute_starts[to_underlying(want)]);
		return;
	}
	const bool is_up{to_underlying(want) > to_underlying(osd.shown_)};
	const auto next{static_cast<Level>(to_underlying(osd.shown_) + (is_up ? 1 : -1))};
	play(osd.icon_,
		format("{}/transition/{}-{}-{}-{}.png",
			s.dir_,
			s.name_,
			is_up ? "up" : "down",
			percent_of(osd.shown_),
			percent_of(next)),
		0,
		s.step_end_);
	osd.shown_ = next;
}

// Plug in / unplug transition first, then the charging loop for as long as it charges.
void step_battery() {
	const bool is_plugged_now{is_plugged()};
	if(osd.is_shown_plugged_ != is_plugged_now) {
		osd.is_shown_plugged_ = is_plugged_now;
		if(is_plugged_now)
			play(osd.icon_, "charging-icons/transition/charge-plug-in.png", 1, k_plug_end); // 0 == 1
		else
			play(osd.icon_, "charging-icons/transition/charge-unplug.png", 1, k_unplug_end);
		return;
	}
	if(is_charging())
		play(osd.icon_, "charging-icons/loop/charging-loop.png", 0, k_frames - 1);
	else
		rest(is_plugged_now ? "charging-icons/static/battery-charging.png" : "charging-icons/static/battery.png");
}

void step_icon() {
	if(kind == Kind::Power)
		step_battery();
	else
		step_level();
}

void on_frame() {
	osd.frame_timer_ = {};
	if(!is_open())
		return;
	if(osd.icon_.is_active_) {
		if(osd.icon_.frame_ == osd.icon_.end_) {
			step_icon();
		} else {
			osd.icon_.frame_ += osd.icon_.step_;
			show_frame(osd.icon_);
		}
	}
	if(osd.icon_.is_active_)
		schedule_frame();
	Island::request_redraw(true);
}

// ---- Content ----------------------------------------------------------------

Object::Handle make_icon(Object::Handle box, const Art& art, float dx = 0.f) {
	const Object::Handle h{context->create_image(box,
		Object::ImageDesc{
			.frame_ = {-art.left_ * k_icon + dx, (.5f - art.center_y_) * k_icon, k_icon, k_icon},
		})};
	context->set_size_mode(h, Object::Axis::Horizontal, Object::SizeMode::Fixed);
	context->set_size_mode(h, Object::Axis::Vertical, Object::SizeMode::Fixed);
	return h;
}

// Sized to the drawing rather than the cell, so layout spacing is measured from the art.
Object::Handle make_icon_box(Object::Handle parent, const Art& art, float shrink = 0.f) {
	return context->create_group(parent, Frame{0.f, 0.f, (art.right_ - art.left_) * k_icon - shrink, k_icon});
}

float get_bar_width() {
	const Art& art{get_sprites().art_};
	return static_cast<float>(k_progress_w) - 2.f * k_pad - k_bar_gap - (art.right_ - art.left_) * k_icon;
}

void build(Object::Handle bg) {

	Object::LayoutData centered{};
	centered.align_   = Object::Alignment::Center;
	centered.justify_ = Object::Justify::Center;
	context->set_layout(bg, centered);
	context->set_clip(bg, true);

	osd.content_ = context->create_group(bg, Frame{0.f, 0.f, static_cast<float>(SysInfoView::get_width()), k_height});

	Object::LayoutData row{};
	row.align_ = Object::Alignment::Center;

	if(kind == Kind::Power) {
		row.justify_ = Object::Justify::Center;
		context->set_layout(osd.content_, row);
		osd.icon_ = Clip{.node_ = make_icon(make_icon_box(osd.content_, k_battery_art), k_battery_art)};
		return;
	}

	row.spacing_ = k_bar_gap;
	row.padding_ = Object::Insets::xy(k_pad, 0.f);
	context->set_layout(osd.content_, row);
	const Art& art{get_sprites().art_};
	osd.icon_ = Clip{.node_ = make_icon(make_icon_box(osd.content_, art), art)};

	const Object::Handle track{context->create_rect(osd.content_,
		Object::RectDesc{
			.frame_  = {.width_ = get_bar_width(), .height_ = k_bar_height},
			.color_  = k_track,
			.radius_ = k_bar_height / 2.f,
		})};
	context->set_clip(track, true); // the level starts inside the round end
	osd.bar_ = context->create_rect(track,
		Object::RectDesc{.frame_ = {.height_ = k_bar_height}, .color_ = Panel::k_primary, .radius_ = k_bar_height / 2.f});
}

void refresh(bool should_animate) {
	float progress{};
	switch(kind) {
		case Kind::Volume: {
			const auto v{SysInfo::get_volume()};
			if(!v)
				return;
			context->rect(osd.bar_).set_color(v->is_muted_ ? k_bar_muted : Panel::k_primary);
			progress = v->level_;
			break;
		}
		case Kind::Brightness: {
			const auto b{SysInfo::get_brightness()};
			if(!b)
				return;
			progress = *b;
			break;
		}
		case Kind::Power: {
			if(!osd.icon_.is_active_)
				step_icon();
			return;
		}
	}
	if(!osd.icon_.is_active_)
		step_icon();

	Widgets::move_to(*context, osd.bar_, Prop::W, clamp(progress, 0.f, 1.f) * get_bar_width(), should_animate);
}

void on_hide() {
	osd.hide_timer_ = {};
	if(is_open() && Island::get_state() == StateType::Osd)
		switch_state(previous);
}

void restart_hide(microseconds after = k_hide_after) {
	Api::cancel_event(osd.hide_timer_);
	osd.hide_timer_ = Api::push_event(after, on_hide, 0.f);
}

// Opens the OSD for `k`, or refreshes it if already showing. switch_state is synchronous,
// so on true the nodes exist and the caller can start extra animations right away.
bool show(Kind k) {
	if(Island::get_island().is_hidden_ || Island::get_island().current_priority_ > Island::k_priority_sys_info)
		return false;
	const StateType s{Island::get_state()};
	if(is_open() && kind == k) {
		refresh(true);
		restart_hide();
		Island::request_redraw(true);
		return false;
	}
	if(s != StateType::Osd)
		previous = s == StateType::Device ? StateManager::get_resting_state() : s;
	kind = k;
	switch_state(StateType::Osd);
	return is_open();
}

// Shared by volume and brightness: animate from the old level when freshly opened, and
// show +/- for the direction of the change.
void level_changed(Kind k, Level from, Level to) {
	const bool is_opened{show(k)};
	if(!is_open() || kind != k)
		return;
	if(is_opened && from != to) {
		osd.shown_ = from;
		step_icon();
	}
}

void on_sysinfo(SysInfo::Update u) {
	// Several sources can change in one wakeup, so each is checked on its own.
	if(SysInfo::has_flag(u, SysInfo::Update::Power)) {
		const auto p{SysInfo::get_power()};
		const auto prev{exchange(last_power, p)};
		if(prev && p && prev->is_plugged_ != p->is_plugged_) {
			const bool is_opened{show(Kind::Power)};
			if(is_open() && kind == Kind::Power) {
				if(is_opened)
					osd.is_shown_plugged_ = prev->is_plugged_;
				step_icon();
				restart_hide();
			}
		} else if(is_open() && kind == Kind::Power) {
			refresh(true);
			Island::request_redraw(true);
		}
	}

	if(SysInfo::has_flag(u, SysInfo::Update::Volume)) {
		const auto v{SysInfo::get_volume()};
		const auto prev{exchange(last_volume, v)};
		// nullopt -> value is (re)connecting, not the user changing anything.
		if(prev && v && *prev != *v)
			level_changed(Kind::Volume, level_of(*prev), level_of(*v));
	}

	if(SysInfo::has_flag(u, SysInfo::Update::Brightness)) {
		const auto b{SysInfo::get_brightness()};
		const auto prev{exchange(last_brightness, b)};
		if(prev && b && *prev != *b)
			level_changed(Kind::Brightness, quarter(*prev), quarter(*b));
	}
}

}

namespace SysInfoView {

void init(Object::Context& arg_ctx, void (*arg_switch_state)(StateType)) {
	context         = &arg_ctx;
	switch_state    = arg_switch_state;
	last_volume     = SysInfo::get_volume();
	last_brightness = SysInfo::get_brightness();
	last_power      = SysInfo::get_power();
	SysInfo::add_listener(on_sysinfo);
}

void shutdown() {
	SysInfo::remove_listener(on_sysinfo);
	stop();
}

void start(Object::Handle arg_bg) {
	stop();
	if(!arg_bg)
		return;
	build(arg_bg);

	if(kind == Kind::Power)
		osd.is_shown_plugged_ = is_plugged();
	else
		osd.shown_ = get_target();
	refresh(false);

	restart_hide();
}

void stop() {
	Api::cancel_event(osd.hide_timer_);
	Api::cancel_event(osd.frame_timer_);
	if(osd.content_) {
		context->set_clip(context->parent(osd.content_), false);
		context->destroy(osd.content_);
		SysInfo::release_controls();
	}
	osd = {};
}

float turn(Dial dial, float dy) {
	const Kind wanted_kind{dial == Dial::Brightness ? Kind::Brightness : Kind::Volume};
	const Kind k{is_open() && kind != Kind::Power ? kind : wanted_kind};
	const auto v{SysInfo::get_volume()};
	const auto b{SysInfo::get_brightness()};
	const bool is_volume{k == Kind::Volume};
	if(dy == 0.f || (is_volume ? !v : !b))
		return 0.f;
	const auto now{steady_clock::now()};
	const bool is_new{now - exchange(scrolled_at, now) > k_scroll_memory};
	if(exchange(scrolled_kind, k) != k || is_new)
		scrolled_level = is_volume ? v->level_ : *b;
	const float wanted{scrolled_level - dy / k_scroll_range};
	const float lowest{is_volume ? 0.f : k_min_brightness};
	const float highest{max(1.f, scrolled_level)}; // another program may have gone past 100 %
	const float level{clamp(wanted, lowest, highest)};
	if(level != scrolled_level || (is_volume && v->is_muted_)) {
		scrolled_level = level;
		is_volume ? SysInfo::set_volume(level) : SysInfo::set_brightness(level);
	} else if(show(k))
		Island::request_redraw(true); // nothing changes at the end, so nobody else would open it
	return (wanted - level) * k_scroll_range;
}

void toggle_mute() {
	if(const auto v{SysInfo::get_volume()})
		SysInfo::set_muted(!v->is_muted_);
}

uint32_t get_width() {
	return kind == Kind::Power ? k_icon_w : k_progress_w;
}

}
