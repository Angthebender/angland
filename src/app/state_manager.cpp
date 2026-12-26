#include "app/state_manager.hpp"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include <xkbcommon/xkbcommon-keysyms.h>

#include "app/API.hpp"
#include "app/clock_tools.hpp"
#include "app/control.hpp"
#include "app/drop.hpp"
#include "app/fullscreen.hpp"
#include "app/idle_pills.hpp"
#include "app/island.hpp"
#include "app/plugins.hpp"
#include "app/settings.hpp"
#include "app/views/calendar_view.hpp"
#include "app/views/cc_bt.hpp"
#include "app/views/cc_wifi.hpp"
#include "app/views/clock_view.hpp"
#include "app/views/control_center.hpp"
#include "app/views/device_view.hpp"
#include "app/views/activity_view.hpp"
#include "app/views/apps_view.hpp"
#include "app/views/inbox_view.hpp"
#include "app/views/music_parts.hpp"
#include "app/views/sound_view.hpp"
#include "app/views/music_player.hpp"
#include "app/views/notification_view.hpp"
#include "app/views/power_view.hpp"
#include "app/views/status_items.hpp"
#include "app/views/swipe_view.hpp"
#include "app/views/sysinfo.hpp"
#include "app/views/timer_ball.hpp"
#include "app/views/timer_view.hpp"
#include "app/views/wallpaper_view.hpp"
#include "app/views/weather_view.hpp"
#include "app/views/widgets.hpp"
#include "backend/effects/compositor_effects.hpp"
#include "backend/wayland.hpp"
#include "config/config.hpp"
#include "scene/animation.hpp"
#include "utils/log.hpp"
#include "utils/memory.hpp"

using namespace std;

namespace {
struct StateSize {
	uint32_t width_{};
	uint32_t height_{};
	float    radius_{};
};

constexpr uint32_t to_px(float size) {
	return static_cast<uint32_t>(size);
}

StateSize size_of(StateType t) {
	switch(t) {
		case StateType::Clock:
		case StateType::Tools:
		case StateType::Custom:
			return {.width_ = SwipeView::get_width(t), .height_ = 38, .radius_ = 19};
		case StateType::MusicPlayer:
			return {.width_ = to_px(MusicPlayerView::k_width), .height_ = to_px(MusicPlayerView::k_height), .radius_ = MusicPlayerView::k_radius};
		case StateType::ControlCenter:
			return {.width_ = to_px(ControlCenter::k_width), .height_ = to_px(ControlCenter::get_height()), .radius_ = ControlCenter::k_radius};
		case StateType::Osd:
			return {.width_ = SysInfoView::get_width(), .height_ = 38, .radius_ = 19};
		case StateType::Device:
			return {.width_ = DeviceView::get_width(), .height_ = to_px(DeviceView::k_height), .radius_ = DeviceView::k_radius};
		case StateType::Activity:
			return {.width_ = to_px(ActivityView::k_width), .height_ = to_px(ActivityView::k_height), .radius_ = ActivityView::k_radius};
		case StateType::Apps:
			return {.width_ = to_px(AppsView::k_width), .height_ = to_px(AppsView::get_height()), .radius_ = AppsView::k_radius};
		case StateType::Power:
			return {.width_ = to_px(PowerView::k_width), .height_ = to_px(PowerView::k_height), .radius_ = PowerView::k_radius};
		case StateType::Inbox:
			return {.width_ = to_px(InboxView::k_width), .height_ = to_px(InboxView::get_height()), .radius_ = InboxView::k_radius};
		case StateType::Wifi:
			return {.width_ = to_px(CcWifi::k_width), .height_ = to_px(CcWifi::k_height), .radius_ = CcWifi::k_radius};
		case StateType::Bluetooth:
			return {.width_ = to_px(CcBT::k_width), .height_ = to_px(CcBT::get_height()), .radius_ = CcBT::k_radius};
		case StateType::Sound:
			return {.width_ = to_px(SoundView::k_width), .height_ = to_px(SoundView::get_height()), .radius_ = SoundView::k_radius};
		case StateType::Calendar:
			return {.width_ = to_px(CalendarView::k_width), .height_ = to_px(CalendarView::get_height()), .radius_ = CalendarView::k_radius};
		case StateType::Wallpaper:
			return {.width_ = to_px(WallpaperView::k_width), .height_ = to_px(WallpaperView::get_height()), .radius_ = WallpaperView::k_radius};
		case StateType::Weather:
			return {.width_ = to_px(WeatherView::k_width), .height_ = to_px(WeatherView::get_height()), .radius_ = WeatherView::k_radius};
	}
	return {.width_ = Island::k_rest_width, .height_ = Island::k_rest_height, .radius_ = Island::k_rest_radius};
}

StateManager::Resources resources{};
Object::Context         ctx{};
Object::Handle          root{};
Object::Handle          bg{};

constexpr float k_hover_scale{1.03f};
constexpr float k_drag_threshold{6.f};
constexpr float k_start_scale{.4f};
constexpr float k_lift_to_hide{14.f};  // how far up a drag has to go to hide the island
constexpr float k_hidden_clearance{6.f};
constexpr float k_drop_widen_delay{150.f};

// The pill is rubber where the volume ends: it gets longer and thinner, then springs back.
constexpr float k_max_stretch{18.f};
constexpr float k_thinning{.3f};       // height lost per pixel stretched
constexpr float k_stretch_push{42.f};   // speed per pixel scrolled past the end
constexpr float k_max_stretch_push{640.f};

float anchor_top{};

StateType resting_state{StateType::Clock}; // collapsed page to return to
bool      is_peeking{}; // a hidden island came back only for an alert, so it leaves the windows their space
bool      is_from_controls{}; // Control Center opened the page, and its back button returns there
bool      has_timer_page{}; // its page hangs under the pill
bool      has_made_way{};   // a fullscreen window left it no monitor, so it went out of the screen
uint32_t  home{};           // the monitor it left for a fullscreen window

void place_root() {
	ctx.set_layout(root,
		Object::LayoutData{
			.padding_ = {.left_ = 0.f, .top_ = anchor_top, .right_ = 0.f, .bottom_ = 0.f},
			.dir_     = Object::Direction::Row,
			.justify_ = Object::Justify::Center,
		});
}

bool is_expended(StateType type) {
	switch(type) {
		case StateType::Clock:
		case StateType::Tools:
		case StateType::Custom:
		case StateType::Osd:
		case StateType::Device:
			return false;

		case StateType::MusicPlayer:
		case StateType::ControlCenter:
		case StateType::Wifi:
		case StateType::Bluetooth:
		case StateType::Sound:
		case StateType::Inbox:
		case StateType::Activity:
		case StateType::Calendar:
		case StateType::Weather:
		case StateType::Wallpaper:
		case StateType::Power:
		case StateType::Apps:
			return true;
	}

	return false;
}

// They open the pill for a moment and give it back.
bool is_passing(StateType type) {
	return type == StateType::Osd || type == StateType::Device;
}

TimerView::Fonts get_timer_fonts() {
	return {.title_ = resources.title_, .body_ = resources.artist_, .caption_ = resources.time_};
}

// The alert never takes away a panel the user opened: the panel grows a row for it.
bool has_banner(StateType type) {
	return is_expended(type) && TimerView::is_alerting();
}

StateSize size_with_banner(StateType type) {
	StateSize size{size_of(type)};
	if(has_banner(type))
		size.height_ += to_px(TimerView::k_banner_height);
	return size;
}

void start_banner(StateType type) {
	const StateSize size{size_of(type)};
	TimerView::start_banner(
		ctx, bg, static_cast<float>(size.height_), static_cast<float>(size.width_), get_timer_fonts());
	ctx.set_padding(bg, {.bottom_ = TimerView::k_banner_height});
}

void on_bg_click(const Object::Event& e) {
	if(e.button_ == Object::Button::Left) {
		if(Island::get_state() == StateType::Device) {
			StateManager::switch_state(DeviceView::is_bluetooth() ? StateType::Bluetooth : resting_state);
			return;
		}
		if(const string plugin{SwipeView::get_plugin_at(e.x_)}; !plugin.empty()) {
			Plugins::click(plugin);
			return;
		}
		// The pill opens what it shows there, else the player.
		const StateType page{SwipeView::get_page_at(e.x_).value_or(StateType::MusicPlayer)};
		StateManager::switch_state(is_expended(Island::get_state()) ? resting_state : page);
	} else if(e.button_ == Object::Button::Right) {
		StateManager::switch_state(is_expended(Island::get_state()) ? resting_state : StateType::ControlCenter);
	} else if(e.button_ == Object::Button::Middle && !is_expended(Island::get_state())) {
		SysInfoView::toggle_mute();
	}
}

void hover(bool is_on);

void spring_to(const Prop p, const float to, const Spring& spring, const float delay = 0.f, AnimCallback on_done = {}, const float push = 0.f) {
	ctx.animate(Object::SAnimDesc{
		.h_ = bg, .to_ = to, .s_ = spring, .delay_ = delay, .p_ = p, .on_done_ = std::move(on_done), .velocity_ = push});
}

void on_pill_settled() {
	if(ctx.is_animating(bg, Prop::W) || ctx.is_animating(bg, Prop::H))
		return;
	Island::set_priority(Island::k_priority_normal);
	// Hover events were dropped during the transition; catch up with the pointer.
	if(ctx.get_hovered() == bg)
		hover(true);
	Island::request_redraw(true);
}

// Width, height and corners share one spring, so the island always changes as one shape.
void resize(const StateSize& size, bool is_expended, const float delay = 0.f) {

	Island::set_priority(is_expended ? Island::k_priority_expended : Island::k_priority_transition);

	AnimCallback on_done{};

	if(!is_expended)
		on_done = on_pill_settled;

	const auto  width{static_cast<float>(size.width_)};
	const auto  height{static_cast<float>(size.height_)};
	const Frame now{ctx.get_frame(bg)};
	const bool  is_growing{width * height > now.width_ * now.height_};
	const auto& spring{is_growing ? Springs::k_expand : Springs::k_collapse};
	spring_to(Prop::W, width, spring, delay, on_done);
	spring_to(Prop::H, height, spring, delay, on_done);
	spring_to(Prop::Radius, size.radius_, spring, delay);
}

void stretch_pill(const float past) {
	const StateSize size{size_of(Island::get_state())};
	const auto      width{static_cast<float>(size.width_)};
	const auto      height{static_cast<float>(size.height_)};
	// The further it is stretched, the less it gives.
	// Measured by the height, because the width may still be on its way to the popup's.
	const float room{clamp(1.f - (height - ctx.get_frame(bg).height_) / (k_max_stretch * k_thinning), 0.f, 1.f)};
	const float speed{max(-ctx.get_velocity(bg, Prop::H) / k_thinning, 0.f)}; // of the pushes before
	const float push{clamp(abs(past) * k_stretch_push * room, 0.f, max(k_max_stretch_push - speed, 0.f))};
	Island::set_priority(Island::k_priority_transition);
	spring_to(Prop::W, width, Springs::k_rubber, 0.f, on_pill_settled, push);
	spring_to(Prop::H, height, Springs::k_rubber, 0.f, on_pill_settled, -push * k_thinning);
	spring_to(Prop::Radius, size.radius_, Springs::k_rubber, 0.f, {}, -push * k_thinning * .5f);
	Island::request_redraw(true);
}

// Lists and sliders inside a page take their own scrolling; what reaches the pill is for the volume, or for the
// brightness while the pointer is on that.
void on_bg_scroll(const Object::Event& e) {
	const StateType state{Island::get_state()};
	if(is_expended(state) || state == StateType::Device)
		return;
	if(const float past{SysInfoView::turn(SwipeView::is_on_brightness(e.x_) ? SysInfoView::Dial::Brightness : SysInfoView::Dial::Volume, e.dy_)}; past != 0.f && Island::get_state() == StateType::Osd)
		stretch_pill(past);
}

void scale_bg(const float to, const Spring& spring = Springs::k_press) {
	spring_to(Prop::Scale, to, spring);
}

void hover(const bool is_on) {
	scale_bg(is_on ? k_hover_scale : 1.f);
}

float get_hidden_y() {
	return -(anchor_top + static_cast<float>(Island::k_rest_height) * k_hover_scale + k_hidden_clearance);
}

void move_island(const float y, const Spring& spring, AnimCallback on_done = {}) {
	ctx.animate(Object::SAnimDesc{
		.h_ = root, .to_ = y, .s_ = spring, .delay_ = 0.f, .p_ = Prop::Y, .on_done_ = std::move(on_done)});
}

constexpr int k_most_zone{400}; // a typo must not push every window off the screen

// The gap above the pill is ours; the one below is ours plus the compositor's window gap. Reserve what makes them equal.
void apply_zone() {
	const auto& config{Config::get_config()};
	int         zone{min<int>(config.zone, k_most_zone)};
	if(has_made_way) // the windows below would move for nothing
		return;
	if(Island::get_island().is_hidden_ || is_peeking)
		zone = 0; // hidden means the windows get the space
	else if(zone < 0)
		zone = max(0, 2 * static_cast<int>(anchor_top) + Island::k_rest_height - CompositorEffects::get_window_gap());
	Wayland::set_exclusive_zone(zone);
}

vector<Object::Handle> take_ghosts() {
	vector<Object::Handle> ghosts{};
	vector<Object::Handle> page{};
	for(const Object::Handle h : ctx.children(bg))
		(ctx.is_ghost(h) ? ghosts : page).push_back(h);
	if(!page.empty()) {
		// As one group: ghosts are centered, and each part on its own would lose its place in the page.
		const Frame          now{ctx.get_frame(bg)};
		const Object::Handle group{ctx.create_group(bg, {.width_ = now.width_, .height_ = now.height_})};
		for(const Object::Handle h : page) {
			ctx.detach(h);
			ctx.attach(h, group);
		}
		ghosts.push_back(ctx.make_ghost(group));
	}
	for(const Object::Handle h : ghosts)
		ctx.detach(h);
	return ghosts;
}

// What the island showed fades out over the first moments of the change instead of vanishing.
void fade_out(const vector<Object::Handle>& ghosts) {
	for(const Object::Handle h : ghosts) {
		ctx.attach(h, bg);
		ctx.move_to_back(h);
		if(ctx.is_animating(h, Prop::Opacity))
			continue;
		ctx.animate(Object::TAnimDesc{
			.h_       = h,
			.to_      = 0.f,
			.t_       = Timings::k_content_out,
			.delay_   = 0.f,
			.p_       = Prop::Opacity,
			.on_done_ = [h] { ctx.destroy(h); },
		});
	}
}

[[nodiscard]] bool has_inside(const Object::Handle outer, Object::Handle inner) {
	while(inner && inner != outer)
		inner = ctx.parent(inner);
	return inner == outer;
}

// Parts that came along from the last view are there already; only what is around them fades in.
void fade_in(const float delay, const bool has_shared_parts) {
	vector<Object::Handle> kids{};
	for(const Object::Handle h : ctx.children(bg)) {
		if(ctx.is_ghost(h))
			continue;
		if(!has_shared_parts || !has_inside(h, MusicParts::get_root()))
			kids.push_back(h);
		else
			for(const Object::Handle rest : {MusicPlayerView::get_rest(), ClockView::get_rest()})
				if(rest)
					kids.push_back(rest);
	}
	for(const Object::Handle h : kids) {
		ctx.set_opacity(h, 0.f);
		ctx.animate(Object::TAnimDesc{
			.h_ = h, .to_ = 1.f, .t_ = Timings::k_content_in, .delay_ = delay, .p_ = Prop::Opacity});
	}
}

void on_hovered([[maybe_unused]] const Object::Event& event) {
	if(is_expended(Island::get_state()) || Island::get_island().current_priority_ > Island::k_priority_hover)
		return;
	hover(ctx.get_hovered() == bg);
}

void on_wifi_clicked();

void on_bt_clicked();

void on_date_clicked();

void on_weather_clicked();

void on_sound_clicked();

void on_settings_clicked();

void on_control_center_back();

void on_page_back();

void on_page_left();

void on_inbox_clicked();

void on_power_clicked();

void on_swipe_page(const StateType page) {
	resting_state = page;
	Island::set_state(page);
	resize(size_of(page), false);
	// The hover-leave of a drag released outside is dropped during the transition.
	if(ctx.get_hovered() != bg && (ctx.get_scale(bg) != 1.f || ctx.is_animating(bg, Prop::Scale)))
		scale_bg(1.f);
	Island::request_redraw(true);
}

void on_status_resize() {
	if(const StateType state{Island::get_state()}; !ctx.is_dragging() && !is_expended(state) && !is_passing(state))
		resize(size_of(state), false);
}

// Dragging the pill up pushes it out of the screen; letting go early drops it back.
void on_lift(const float dy, const bool is_released) {
	if(!is_released) {
		ctx.cancel_animation(root, Prop::Y);
		ctx.set_prop(root, Prop::Y, min(dy, 0.f));
	} else if(dy <= -k_lift_to_hide) {
		StateManager::hide();
	} else {
		move_island(0.f, Springs::k_expand);
	}
	Island::request_redraw(true);
}

void on_tool(const ToolsView::Tool tool) {
	switch(tool) {
		case ToolsView::Tool::Calendar: return StateManager::switch_state(StateType::Calendar);
		case ToolsView::Tool::Weather: return StateManager::switch_state(StateType::Weather);
		case ToolsView::Tool::Timer: return StateManager::is_timer_open() ? StateManager::close_timer() : StateManager::open_timer();
		case ToolsView::Tool::Wallpaper: return StateManager::switch_state(StateType::Wallpaper);
		case ToolsView::Tool::Activity: return StateManager::switch_state(StateType::Activity);
		case ToolsView::Tool::Controls: return StateManager::switch_state(StateType::ControlCenter);
		case ToolsView::Tool::Settings: return Control::open_settings();
		case ToolsView::Tool::Power: return StateManager::switch_state(StateType::Power);
		case ToolsView::Tool::Apps: return StateManager::switch_state(StateType::Apps);
	}
}

void start_view(StateType state, float delay);

void refresh_focus() {
	// The alert comes on its own, while the user may be typing somewhere else.
	Wayland::set_keyboard_focusable(is_expended(Island::get_state()) || (has_timer_page && !TimerView::is_alerting()));
}

void start_timer_page() {
	if(has_timer_page)
		return;
	has_timer_page = true;
	TimerView::start(ctx, Drop::get_panel(), get_timer_fonts());
	refresh_focus();
	StateManager::refresh_timer();
}

// The ball opens what it stands for; the free space of its panel closes it.
void on_drop_click(const Object::Event& e) {
	if(e.button_ != Object::Button::Left)
		return;
	if(has_timer_page) {
		StateManager::close_timer();
		return;
	}
	TimerView::select(TimerBall::is_stopwatch() ? TimerView::Tab::Stopwatch : TimerView::Tab::Timer);
	StateManager::open_timer();
}

// A page may be as wide as the surface; with a ball beside it, both have to fit.
void make_room_for_ball() {
	static bool has_room{};
	const bool  has_ball{TimerBall::has_clock()};
	// Rebuilding the page comes back here, so remember first.
	if(exchange(has_room, has_ball) == has_ball)
		return;
	Widgets::reserve_ball(has_ball);
	const StateType state{Island::get_state()};
	if(has_ball && state == StateType::Custom && !ctx.is_dragging() && !StateManager::is_hidden() &&
		static_cast<float>(SwipeView::get_width(state)) > Widgets::get_page_max_width())
		start_view(state, 0.f);
}
}

namespace StateManager {
void init(const Resources& arg_resources) {
	resources = arg_resources;

	anchor_top = Settings::get_settings().anchor_top_;
	root = ctx.create_root(Island::k_rest_width, Island::k_rest_height);

	bg = ctx.create_rect(root,
		Object::RectDesc{
			.frame_ =
			Frame{
				.x_      = 0.f,
				.y_      = 0.f,
				.width_  = static_cast<float>(Island::k_rest_width),
				.height_ = static_cast<float>(Island::k_rest_height),
			},

			.color_  = Settings::get_tint(),
			.radius_ = Island::k_rest_radius,
			.light_  = Island::k_edge_light,
		});

	place_root();

	ctx.set_size_mode(bg, Object::Axis::Horizontal, Object::SizeMode::Fixed);
	ctx.set_size_mode(bg, Object::Axis::Vertical, Object::SizeMode::Fixed);
	ctx.on_click(bg, on_bg_click);
	ctx.set_drag_threshold(k_drag_threshold);
	ctx.set_pivot(bg, .5f, 0.f);
	// Hover grows only the capsule: scaled content would move its items by fractions of a pixel each frame.
	ctx.set_scale_inherited(bg, false);
	ctx.on(bg, Object::EventType::HoverEnter | Object::EventType::HoverLeave, on_hovered);
	ctx.on(bg, Object::EventType::Scroll, on_bg_scroll);

	IdlePills::init(resources.main_font_);
	SysInfoView::init(ctx, [](const StateType state) {
		if(state == StateType::Osd)
			StateManager::avoid_fullscreen();
		StateManager::switch_state(state);
	});
	DeviceView::init(ctx, {.title_ = resources.title_, .body_ = resources.artist_, .caption_ = resources.time_});
	NotificationView::init({.title_ = resources.label_, .body_ = resources.artist_});
	SwipeView::init(ctx, {.clock_ = resources.main_font_}, on_swipe_page, on_lift, on_tool);
	TimerView::init();
	StatusItems::init(ctx, on_status_resize);
	Drop::init(ctx, root, bg, on_drop_click);
	TimerBall::init(ctx, Drop::get_ball(), resources.time_);
	apply_zone();
}

Object::Context& get_context() {
	return ctx;
}

void start() {
	// It arrives as a dot that opens into the pill.
	const auto side{static_cast<float>(Island::k_rest_height)};
	ctx.set_size(bg, side, side);
	ctx.set_scale(bg, k_start_scale);
	ctx.set_opacity(bg, 0.f);
	ctx.animate(Object::TAnimDesc{
		.h_ = bg, .to_ = 1.f, .t_ = Timings::k_quick, .delay_ = 0.f, .p_ = Prop::Opacity});
	resting_state = Settings::get_settings().resting_page_;
	switch_state(resting_state);
	scale_bg(1.f, Springs::k_expand);
}

}

namespace {

bool is_covered(const uint32_t output) {
	// Mirrored, it is enough that one monitor shows it.
	return Wayland::is_mirroring() ? ranges::all_of(Wayland::get_outputs(), Fullscreen::covers) : Fullscreen::covers(output);
}

// Over a fullscreen window it stays only for what cannot wait, or for what the user opened there.
bool is_needed() {
	const StateType state{Island::get_state()};
	return is_expended(state) || has_timer_page || TimerView::is_alerting();
}

}

namespace StateManager {

void sync_surface(const float dt_ms) {
	if(!root)
		return;
	const auto [surface_w, surface_h] = Wayland::get_surface_size();
	const auto width{static_cast<float>(surface_w)};
	const auto height{static_cast<float>(surface_h)};
	ctx.set_size(root, width, height);
	TimerView::follow();
	ctx.layout();

	Drop::follow(dt_ms);
	// Behind the screen edge there is nothing to keep warm.
	if(is_hidden() && Drop::is_out() && !Drop::is_moving() && !ctx.is_animating(root, Prop::Y))
		Drop::reset();

	const Liquid::Pair shape{Drop::get_pair()};
	const Frame        f{ctx.get_absolute_frame(bg)};
	const Liquid::Shape& drop{shape.second_};
	const float        swell{shape.blend_ * .25f};
	float              left{f.x_}, top{f.y_}, right{f.x_ + f.width_}, bottom{f.y_ + f.height_};
	if(drop.width_ > 0.f) {
		left   = min(left, drop.x_) - swell;
		top    = min(top, drop.y_) - swell;
		right  = max(right, drop.x_ + drop.width_) + swell;
		bottom = max(bottom, drop.y_ + drop.height_) + swell;
	}
	Wayland::set_island_area(left, top, right - left, bottom - top);
	// If it is out over a fullscreen window, it is there for a reason, or on its way out.
	const bool is_over{Wayland::is_mirroring() ? ranges::any_of(Wayland::get_outputs(), Fullscreen::covers) && is_needed()
	                                           : Fullscreen::covers(Wayland::get_active_output())};
	Wayland::set_above_fullscreen(is_over && (!is_hidden() || ctx.is_animating(root, Prop::Y)));

	// Input follows where the island is heading, so the pointer meets the final shape right away.
	if(ctx.is_pressed()) {
		Wayland::set_input_areas(array{Frame{0.f, 0.f, width, height}}); // leaving the surface would end the drag
	} else if(Island::get_island().is_hidden_) {
		Wayland::set_input_areas(array{Island::get_reveal_area(width)});
	} else {
		const Frame now{ctx.get_frame(bg)};
		const auto  target = [](Prop p, float v) { return ctx.get_anim_target(bg, p).value_or(v); };
		const float scale{target(Prop::Scale, ctx.get_scale(bg))};
		const float w{target(Prop::W, now.width_) * scale};
		const Frame body{(width - w) * .5f, anchor_top, w, target(Prop::H, now.height_) * scale};
		Wayland::set_input_areas(array{body, Drop::get_target(body)});
	}

	const bool is_blur{Settings::get_settings().is_blur_ && bottom > 0.f};
	Wayland::set_blur(is_blur);
	if(is_blur)
		Wayland::set_blur_shape(shape);
}

}

namespace {

uint32_t find_free_output() {
	const vector<uint32_t> all{Wayland::get_outputs()};
	vector<uint32_t>       outputs{
		Wayland::find_output(CompositorEffects::get_focused_monitor()), home, Wayland::get_active_output()};
	outputs.append_range(all);
	const auto it{ranges::find_if(outputs, [&all](uint32_t o) { return ranges::contains(all, o) && !is_covered(o); })};
	return it == outputs.end() ? 0 : *it;
}

void come_down() {
	if(!StateManager::is_hidden() && ctx.get_anim_target(root, Prop::Y).value_or(ctx.get_prop(root, Prop::Y).value_or(0.f)) != 0.f)
		move_island(0.f, Springs::k_drop);
}

void change_monitor() {
	if(StateManager::is_hidden())
		return;
	const uint32_t here{Wayland::get_active_output()};
	const uint32_t free{find_free_output()};
	if(is_needed() || !is_covered(here) || free == 0) {
		come_down();
		StateManager::refresh_cover();
		return;
	}
	StateManager::move_to(free);
	home = here;
	ctx.cancel_animation(root, Prop::Y);
	ctx.set_prop(root, Prop::Y, 0.f);
	Island::request_redraw(true);
}

void slide_away();

}

namespace StateManager {

void refresh_cover() {
	if(ctx.is_dragging())
		return;
	const uint32_t here{Wayland::get_active_output()};
	const uint32_t free{find_free_output()};
	if(!is_hidden() && has_made_way && !is_covered(here))
		has_made_way = is_peeking = false; // the window left while an alert was out, so the island stays
	if(is_hidden()) {
		if(!has_made_way || free == 0)
			return;
		has_made_way = false;
		is_peeking   = false;
		move_to(free);
		show(resting_state);
	} else if(is_needed()) {
		return;
	} else if(!is_covered(here)) {
		if(home != 0 && !is_covered(home))
			move_to(home); // back to where the window was
	} else if(free == 0) {
		has_made_way = true;
		slide_away();
	} else if(ctx.get_anim_target(root, Prop::Y) != get_hidden_y()) {
		move_island(get_hidden_y(), Springs::k_collapse, change_monitor);
	}
	Island::request_redraw(true);
}

bool is_put_away() {
	return has_made_way;
}

void hide() {
	has_made_way = false;
	slide_away();
}
}

namespace {
void slide_away() {
	if(TimerView::is_alerting())
		ClockTools::stop_countdown(); // pushing the alert away answers it, and may have hidden the island already
	if(Island::get_island().is_hidden_)
		return;
	if(is_expended(Island::get_state()) || is_passing(Island::get_state()))
		start_view(resting_state, 0.f);
	Island::set_hidden(true);
	IdlePills::set_hidden(true);
	is_peeking = false;
	StateManager::close_timer();
	StateManager::refresh_timer();
	apply_zone();
	move_island(get_hidden_y(), Springs::k_collapse, [] {
		if(!Island::get_island().is_hidden_)
			return;
		// Nobody can see it: no clock, no bars.
		StateManager::stop();
		Island::set_priority(Island::k_priority_normal);
	});
	Island::request_redraw(true);
}
}

namespace StateManager {

void show(const StateType state) {
	if(!Island::get_island().is_hidden_) {
		if(exchange(is_peeking, false))
			apply_zone();
		if(state != Island::get_state())
			switch_state(state);
		return;
	}
	Island::set_hidden(false);
	IdlePills::set_hidden(false);
	apply_zone();
	// It comes down small and opens on the way.
	if(const auto side{static_cast<float>(Island::k_rest_height)}; ctx.get_prop(root, Prop::Y).value_or(0.f) <= get_hidden_y() * .9f) {
		for(const Prop p : {Prop::W, Prop::H, Prop::Radius, Prop::Scale})
			ctx.cancel_animation(bg, p);
		ctx.set_size(bg, side, side);
		ctx.set_scale(bg, 1.f);
		ctx.rect(bg).set_radius(Island::k_rest_radius);
	}
	start_view(state, k_drop_widen_delay);
	move_island(0.f, Springs::k_drop);
}

void move_to(const uint32_t output) {
	const uint32_t here{Wayland::get_active_output()};
	const auto     there{IdlePills::get_shape(output)};
	if(!there || output == here)
		return;
	home = 0;
	const Frame now{ctx.get_absolute_frame(bg)};
	IdlePills::leave_behind(here,
		{.x_ = now.x_, .y_ = now.y_, .width_ = now.width_, .height_ = now.height_, .radius_ = ctx.rect(bg).get_radius()});
	if(!Wayland::activate(output))
		return;
	if(is_hidden())
		return; // it comes down over there
	ctx.pointer_cancel();
	const StateType state{is_expended(Island::get_state()) || is_passing(Island::get_state()) ? resting_state : Island::get_state()};
	const Frame     body{ctx.get_frame(bg)};
	const bool      is_same{state == Island::get_state() && body.width_ == there->width_ && body.height_ == there->height_};
	if(!is_same) {
		// It goes on from the pill that was there; what it showed stays behind.
		stop();
		for(const Prop p : {Prop::W, Prop::H, Prop::Radius, Prop::Scale})
			ctx.cancel_animation(bg, p);
		ctx.set_size(bg, there->width_, there->height_);
		ctx.set_scale(bg, 1.f);
		ctx.rect(bg).set_radius(there->radius_);
		start_view(state, 0.f);
	}
	const auto [width, height] = Wayland::get_surface_size();
	ctx.set_size(root, static_cast<float>(width), static_cast<float>(height));
	ctx.layout(); // the pointer may be on it already
	Island::request_redraw(true);
}

void follow_focus() {
	if(const uint32_t output{Wayland::find_output(CompositorEffects::get_focused_monitor())}; output != 0) {
		const bool is_new{output != Wayland::get_active_output()};
		move_to(output);
		if(is_new && !is_hidden() && is_covered(output))
			ctx.set_prop(root, Prop::Y, get_hidden_y()); // it comes down over the window
	}
	come_down();
}

void avoid_fullscreen() {
	if(!is_hidden() && Fullscreen::covers(Wayland::find_output(CompositorEffects::get_focused_monitor())))
		return; // it is on a free one, or there is none
	follow_focus();
}

bool is_busy() {
	return is_expended(Island::get_state()) || is_passing(Island::get_state()) || has_timer_page || TimerView::is_alerting() ||
		ctx.is_dragging();
}

void raise_alert() {
	if(!is_expended(Island::get_state()))
		follow_focus();
	if(Island::get_island().is_hidden_) {
		is_peeking = true;
		show(resting_state); // which finds the alert and lets it out
	} else if(const StateType state{Island::get_state()}; has_banner(state)) {
		start_banner(state);
		refresh_size();
	} else {
		start_timer_page();
	}
}

void end_alert() {
	if(is_peeking) {
		slide_away();
	} else if(has_timer_page) {
		close_timer();
	} else if(is_expended(Island::get_state())) {
		TimerView::stop_banner();
		ctx.set_padding(bg, {});
		refresh_size();
	}
}

void open_timer() {
	if(is_hidden())
		show(resting_state);
	else if(is_expended(Island::get_state()))
		switch_state(resting_state);
	start_timer_page();
}

void close_timer() {
	if(!exchange(has_timer_page, false))
		return;
	TimerView::stop();
	refresh_focus();
	refresh_timer();
	refresh_cover();
}

bool is_timer_open() {
	return has_timer_page;
}

void refresh_timer() {
	const bool has_ball{TimerBall::has_clock()};
	const bool is_free{!is_expended(Island::get_state())}; // a panel takes the drop in
	if(is_hidden()) {
		// What is out leaves together with the pill; nothing new comes out behind the screen edge.
		if(Drop::get_place() == DropMotion::Place::Below || !has_ball)
			has_ball ? Drop::rest() : Drop::absorb();
	} else if(has_timer_page) {
		Drop::open(TimerView::k_width, TimerView::get_height(), TimerView::k_radius);
	} else if(has_ball && is_free) {
		Drop::rest();
	} else {
		Drop::absorb();
	}
	ClockTools::set_watching(ClockTools::Viewer::Ball, !is_hidden() && Drop::get_place() == DropMotion::Place::Side);
	make_room_for_ball();
}

bool is_hidden() {
	return Island::get_island().is_hidden_;
}

StateType get_resting_state() {
	return resting_state;
}

void set_resting_state(const StateType page) {
	if(resting_state == page)
		return;
	resting_state = page;
	if(!is_hidden() && !is_expended(Island::get_state()))
		switch_state(page);
}

void toggle_glance() {
	// From anywhere but Glance itself it leads there: a hidden island, an open panel, the clock or the tools.
	const uint32_t here{Wayland::get_active_output()};
	follow_focus();
	const bool is_open{!is_hidden() && !is_expended(Island::get_state()) && resting_state == StateType::Custom &&
		Wayland::get_active_output() == here};
	resting_state = is_open ? StateType::Clock : StateType::Custom;
	show(resting_state);
}

void apply_config(const bool should_rebuild) {
	anchor_top = Settings::get_settings().anchor_top_;
	ctx.rect(bg).set_color(Settings::get_tint());
	IdlePills::refresh();
	place_root();
	apply_zone();
	if(should_rebuild && !is_hidden() && !is_expended(Island::get_state()))
		switch_state(resting_state);
	Island::request_redraw(true);
}

void refresh_zone() {
	apply_zone();
}

void switch_state(const StateType state) {
	// Whoever opens a page on a pill that only came for an alert wants it to stay.
	if(is_expended(state) && !is_hidden() && exchange(is_peeking, false))
		apply_zone();
	start_view(state, 0.f);
	refresh_cover();
}

void refresh_plugins() {
	SwipeView::refresh_plugins();
	Island::request_redraw(true);
}

void rebuild_pill() {
	const StateType state{Island::get_state()};
	if(!is_hidden() && (state == StateType::Clock || state == StateType::Custom || state == StateType::Tools))
		switch_state(state);
}

void refresh_size() {
	const StateType state{Island::get_state()};
	resize(size_with_banner(state), is_expended(state));
	Island::request_redraw(true);
}
}

namespace {
void start_view(const StateType state, const float delay) {
	const bool                   takes_parts{state == StateType::MusicPlayer || SwipeView::takes_parts(state)};
	const bool                   has_shared_parts{takes_parts && MusicParts::pick_up()};
	const vector<Object::Handle> ghosts{take_ghosts()};
	StateManager::stop();
	// The next state looks up again whatever fallback it needs, e.g. for a CJK title.
	Api::release_font_fallbacks();
	Utils::trim_heap();

	is_from_controls = Island::get_state() == StateType::ControlCenter;
	Island::set_state(state);
	if(is_expended(state))
		StateManager::close_timer();
	refresh_focus();
	if(ctx.get_scale(bg) != 1.f || ctx.is_animating(bg, Prop::Scale))
		scale_bg(1.f);

	switch(state) {
		case StateType::Clock:
		case StateType::Tools:
		case StateType::Custom:
			SwipeView::start(bg, state);
			break;

		case StateType::MusicPlayer:
			MusicPlayerView::start(ctx,
				bg,
				{
					.title_  = resources.title_,
					.artist_ = resources.artist_,
					.time_   = resources.time_,
				});
			break;

		case StateType::ControlCenter:
			ControlCenter::start(ctx,
				bg,
				{
					.major_font   = resources.main_font_,
					.minor_font   = resources.artist_,
					.label_font   = resources.label_,
					.caption_font = resources.time_,
				},
				{
					.on_wifi_clicked = on_wifi_clicked,
					.on_bt_clicked   = on_bt_clicked,
					.on_date_clicked = on_date_clicked,
					.on_weather_clicked = on_weather_clicked,
					.on_sound_clicked = on_sound_clicked,
					.on_inbox_clicked = on_inbox_clicked,
					.on_power_clicked = on_power_clicked,
					.on_settings_clicked = on_settings_clicked,
				}
				);
			break;

		case StateType::Osd:
			SysInfoView::start(bg);
			break;

		case StateType::Device:
			DeviceView::start(bg);
			break;

		case StateType::Activity:
			ActivityView::start(ctx,
				bg,
				{.title_ = resources.title_, .label_ = resources.label_, .body_ = resources.artist_, .caption_ = resources.time_},
				on_page_back);
			break;
		case StateType::Apps:
			AppsView::start(ctx, bg, {.body_ = resources.artist_, .caption_ = resources.time_}, on_page_left);
			break;
		case StateType::Power:
			PowerView::start(ctx, bg, resources.time_, on_page_left);
			break;
		case StateType::Inbox:
			InboxView::start(ctx,
				bg,
				{.title_ = resources.title_, .label_ = resources.label_, .body_ = resources.artist_, .caption_ = resources.time_},
				on_page_back,
				on_page_left);
			break;

		case StateType::Wifi:
			CcWifi::start(ctx,
				bg,
				{
					.major_font   = resources.main_font_,
					.minor_font   = resources.artist_,
					.label_font   = resources.label_,
					.caption_font = resources.time_,
				},
				on_control_center_back);
			break;

		case StateType::Bluetooth:
			CcBT::start(ctx,
				bg,
				{
					.major_font   = resources.main_font_,
					.minor_font   = resources.artist_,
					.label_font   = resources.label_,
					.caption_font = resources.time_,
				},
				on_control_center_back);
			break;

		case StateType::Sound:
			SoundView::start(ctx,
				bg,
				{
					.major_font   = resources.main_font_,
					.minor_font   = resources.artist_,
					.label_font   = resources.label_,
					.caption_font = resources.time_,
				},
				on_page_back);
			break;

		case StateType::Calendar:
			CalendarView::start(ctx,
				bg,
				{.title_ = resources.title_, .body_ = resources.artist_, .caption_ = resources.time_},
				on_page_back);
			break;

		case StateType::Wallpaper:
			WallpaperView::start(ctx, bg, {.title_ = resources.title_, .body_ = resources.artist_, .caption_ = resources.time_}, on_page_back);
			break;

		case StateType::Weather:
			WeatherView::start(ctx,
				bg,
				{.title_ = resources.title_, .body_ = resources.artist_, .caption_ = resources.time_},
				on_page_back);
			break;
	}

	if(has_banner(state))
		start_banner(state);
	ctx.set_clip(bg, true);
	fade_in(delay + Timings::k_content_in_delay, has_shared_parts);
	fade_out(ghosts);
	resize(size_with_banner(state), is_expended(state), delay);
	MusicParts::land();
	// Closing a panel does not answer the alert it showed: it hangs under the pill from now on.
	if(!is_expended(state) && TimerView::is_alerting())
		start_timer_page();
	StateManager::refresh_timer();
	if(!is_expended(state) && !is_passing(state)) {
		DeviceView::on_rest();
	}

	Island::request_redraw(true);
}
}

namespace StateManager {

void handle_key(const Wayland::KeyEvent& event) {
	const auto has_modifier = [&event](Wayland::KeyModifier m) { return (event.modifiers & to_underlying(m)) != 0; };
	if(ctx.dispatch_key({
		   .keysym_    = event.keysym,
		   .text_      = event.text,
		   .is_shift_  = has_modifier(Wayland::KeyModifier::Shift),
		   .is_ctrl_   = has_modifier(Wayland::KeyModifier::Ctrl),
		   .is_alt_    = has_modifier(Wayland::KeyModifier::Alt),
		   .is_super_  = has_modifier(Wayland::KeyModifier::Super),
		   .is_repeat_ = event.is_repeat,
	   })) {
		Island::request_redraw(true);
		return;
	}
	if(event.keysym != XKB_KEY_Escape || event.is_repeat)
		return;
	if(is_expended(Island::get_state()))
		switch_state(resting_state);
	else
		close_timer();
}

void stop() {
	switch(Island::get_state()) {
		case StateType::Clock:
		case StateType::Tools:
		case StateType::Custom:
			SwipeView::stop();
			break;
		case StateType::MusicPlayer:
			MusicPlayerView::stop();
			break;
		case StateType::Osd:
			SysInfoView::stop();
			break;
		case StateType::Device:
			DeviceView::stop();
			break;
		case StateType::Activity:
			ActivityView::stop();
			break;
		case StateType::Apps:
			AppsView::stop();
			break;
		case StateType::Power:
			PowerView::stop();
			break;
		case StateType::Inbox:
			InboxView::stop();
			break;
		case StateType::ControlCenter:
			ControlCenter::stop();
			break;
		case StateType::Wifi:
			CcWifi::stop();
			break;
		case StateType::Bluetooth:
			CcBT::stop();
			break;
		case StateType::Sound:
			SoundView::stop();
			break;
		case StateType::Calendar:
			CalendarView::stop();
			break;
		case StateType::Weather:
			WeatherView::stop();
			break;
		case StateType::Wallpaper:
			WallpaperView::stop();
			break;

		default:
			break;
	}
	// Pages still fading out hold textures, which must go before the renderer does.
	for(const Object::Handle h : take_ghosts())
		ctx.destroy(h);
}

}

namespace {

void on_wifi_clicked() {
	StateManager::switch_state(StateType::Wifi);
}

void on_bt_clicked() {
	StateManager::switch_state(StateType::Bluetooth);
}

void on_date_clicked() {
	StateManager::switch_state(StateType::Calendar);
}

void on_weather_clicked() {
	StateManager::switch_state(StateType::Weather);
}

void on_inbox_clicked() {
	StateManager::switch_state(StateType::Inbox);
}

void on_power_clicked() {
	StateManager::switch_state(StateType::Power);
}

void on_page_left() {
	StateManager::switch_state(resting_state);
}

void on_sound_clicked() {
	StateManager::switch_state(StateType::Sound);
}

void on_settings_clicked() {
	Control::open_settings();
	StateManager::switch_state(resting_state);
}

void on_control_center_back() {
	StateManager::switch_state(StateType::ControlCenter);
}

void on_page_back() {
	StateManager::switch_state(is_from_controls ? StateType::ControlCenter : resting_state);
}

}
