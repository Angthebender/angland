#include "app/API.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>
#include <utility>

#include "app/attention.hpp"
#include "app/fullscreen.hpp"
#include "app/calendars.hpp"
#include "app/card.hpp"
#include "app/control.hpp"
#include "app/drop.hpp"
#include "app/idle_pills.hpp"
#include "app/inbox.hpp"
#include "app/island.hpp"
#include "app/plugins.hpp"
#include "app/views/inbox_view.hpp"
#include "app/main_loop.hpp"
#include "app/settings.hpp"
#include "app/state_manager.hpp"
#include "app/views/calendar_view.hpp"
#include "app/views/clock_view.hpp"
#include "app/views/control_center.hpp"
#include "app/views/custom_view.hpp"
#include "app/views/device_view.hpp"
#include "app/views/notification_view.hpp"
#include "app/views/status_items.hpp"
#include "app/views/sysinfo.hpp"
#include "app/views/timer_view.hpp"
#include "app/views/sound_view.hpp"
#include "app/views/tools_view.hpp"
#include "app/views/weather_view.hpp"
#include "app/launcher.hpp"
#include "app/wallpapers.hpp"
#include "app/weather.hpp"
#include "backend/effects/compositor_effects.hpp"
#include "backend/privacy/privacy.hpp"
#include "backend/screens.hpp"
#include "backend/session/session.hpp"
#include "backend/shortcuts/shortcuts.hpp"
#include "backend/sysinfo/sysinfo.hpp"
#include "backend/timer.hpp"
#include "backend/wayland.hpp"
#include "backend/wminfo/wminfo.hpp"
#include "config/config.hpp"
#include "gpu/driver_memory.hpp"
#include "gpu/gpu_select.hpp"
#include "gpu/gpu_surface.hpp"
#include "graphics/renderer.hpp"
#include "graphics/text.hpp"
#include "music/media.hpp"
#include "music/spotify_bridge.hpp"
#include "scene/render.hpp"
#include "utils/log.hpp"
#include "utils/struct.hpp"

using namespace std;
using namespace chrono;

namespace {

const Island::IslandState* island{};

Renderer::GpuRenderer renderer{};

// The surface is one fixed size on every monitor: the widest page (640) with the room its spring and hover need,
// and the tallest panel (452) with a timer's alert under it, below the largest gap the settings allow.
constexpr uint16_t k_surface_width{680};
constexpr uint16_t k_surface_height{Config::k_anchor_top_max + 480 + static_cast<uint16_t>(TimerView::k_banner_height)};

// Touching the screen edge has to be on purpose before a hidden island comes back.
constexpr auto     k_reveal_dwell{milliseconds{120}};
Timer::EventHandle reveal_timer{};

void on_pointer_enter(uint32_t output, bool is_pressed) {
	if(is_pressed || !StateManager::is_busy())
		StateManager::move_to(output);
	if(!StateManager::is_hidden())
		return;
	Timer::cancel(reveal_timer);
	reveal_timer = Timer::push(duration_cast<microseconds>(k_reveal_dwell),
		[] {
			reveal_timer = {};
			StateManager::show(StateManager::get_resting_state());
		},
		0.f);
}

// Wayland input only feeds the scene's state machine and queues events; callbacks run later
// from Api::run via dispatch_events(), outside Wayland dispatch.
void on_pointer_motion(float x, float y, float center_x) {
	StateManager::get_context().pointer_move(x, y, center_x);
}

void on_pointer_button(Wayland::PointerButton button, bool is_pressed) {
	Object::Button b{};
	switch(button) {
		case Wayland::PointerButton::Left:
			b = Object::Button::Left;
			break;
		case Wayland::PointerButton::Right:
			b = Object::Button::Right;
			break;
		case Wayland::PointerButton::Middle:
			b = Object::Button::Middle;
			break;
		case Wayland::PointerButton::Other:
			return;
	}
	Object::Context& ctx{StateManager::get_context()};
	const bool was_dragging{ctx.is_dragging()};
	ctx.pointer_button(b, is_pressed);
	if(was_dragging && !ctx.is_dragging())
		StateManager::refresh_cover(); // a window may have gone fullscreen meanwhile
	if(is_pressed && ctx.is_pressed())
		Wayland::grab_input();
	Island::request_redraw(true); // sets the input area for what is pressed now
}

void on_pointer_scroll(float dy) {
	StateManager::get_context().pointer_scroll(dy);
}

void start_privacy() {
	Privacy::set_listener([](const Privacy::State& state) {
		const StatusItems::Privacy privacy{
			.is_camera_on_ = state.is_camera_on_,
			.is_mic_on_    = state.is_mic_on_,
			.is_mic_muted_ = state.is_mic_muted_,
		};
		StatusItems::set_privacy(privacy);
		IdlePills::set_privacy(privacy);
		SoundView::refresh_mic();
	});
	Privacy::Paths paths{};
#ifndef NDEBUG
	// Test hook: a directory with fake devices, so that no test has to turn on a camera.
	if(const char* const dev{getenv("ANGLAND_TEST_DEV_DIR")})
		paths.dev_ = dev;
#endif
	Privacy::init(std::move(paths));
}

void refresh_weather() {
	WeatherView::refresh();
	ControlCenter::refresh_weather();
	CustomView::refresh_weather();
	ToolsView::refresh_weather();
}

void on_pointer_leave() {
	Timer::cancel(reveal_timer);
	reveal_timer = {};
	StateManager::get_context().pointer_cancel();
}

}

namespace Api {
void init() {
	Config::init();
	Log::logger(Log::LogLevel::Debug, "Config initialized successfully");

	const Config::AnglandConfig& config{Config::get_config()};
	island = &Island::get_island();

	Settings::init();
	Log::logger(Log::LogLevel::Debug, "Settings initialized successfully");

	Wayland::init(k_surface_width, k_surface_height, 0, config.all_monitors);
	Log::logger(Log::LogLevel::Debug, "Wayland initialized successfully");

	Text::init();
	Log::logger(Log::LogLevel::Debug, "Text initialized successfully");

	Renderer::init();
	Log::logger(Log::LogLevel::Debug, "Renderer initialized successfully");

	Timer::init();
	Log::logger(Log::LogLevel::Debug, "Timer initialized successfully");

	Media::init();
	SpotifyBridge::init();
	Log::logger(Log::LogLevel::Debug, "Media initialized successfully");

	SysInfo::init();
	if(Wayland::can_set_warmth())
		SysInfo::set_dimmer(Wayland::set_dimming); // a desktop has no backlight
	Log::logger(Log::LogLevel::Debug, "Sysinfo initialized successfully");

	start_privacy();
	Log::logger(Log::LogLevel::Debug, "Privacy initialized successfully");

	CompositorEffects::start(Settings::get_tint()[3]);
	Wayland::set_mirrored(config.mirror_monitors);
	Wayland::activate(Wayland::find_output(CompositorEffects::get_focused_monitor()));
	Glass::apply(Settings::get_glass());
	Shortcuts::start(config.shortcuts);
	Calendars::init(CalendarView::refresh);
	Weather::init(refresh_weather);
	Attention::init(CustomView::refresh_workspaces);
	Fullscreen::init(StateManager::refresh_cover);

	Wayland::set_pointer_callbacks({
		.motion_ = on_pointer_motion,
		.button_ = on_pointer_button,
		.scroll_ = on_pointer_scroll,
		.leave_  = on_pointer_leave,
		.enter_  = on_pointer_enter,
	});

	Card::init();
	Plugins::init(StateManager::refresh_plugins, StateManager::rebuild_pill);
	Inbox::set_listener([] {
		InboxView::refresh();
		ControlCenter::refresh_inbox();
	});
	Wayland::set_keyboard_callbacks({.key = StateManager::handle_key});

	Log::logger(Log::LogLevel::Debug, "Initialization completed successfully");
}

FontHandle load_font(string_view family, unsigned pixel_size, Text::Weight weight) {
	return Text::load_font(family, pixel_size, weight);
}

void unload_font(FontHandle font) {
	Text::unload_font(font);
}

void release_font_fallbacks() {
	Text::release_fallbacks();
}

const Island::IslandState& get_island() {
	return *island;
}

Timer::EventHandle push_event(microseconds duration, void (*callback)(), float priority) {
	return Timer::push(duration, callback, priority);
}

bool cancel_event(Timer::EventHandle event) {
	return Timer::cancel(event);
}

void clear_status() {
	ClockView::stop();
	StateManager::get_context().clear();
}

void run() {
	auto        last{steady_clock::now()};
	auto&       ctx{StateManager::get_context()};
	const auto& settings{Settings::get_settings()};

	while(island->is_running_) {

		const nanoseconds frame_interval{settings.fps_ == 0 ? 0ns : nanoseconds{1s} / settings.fps_};
		const nanoseconds frame_delay{frame_interval - (steady_clock::now() - last)};

		Wayland::set_moving(ctx.is_animating());
		bool has_stepped{};
		if(island->should_redraw_ && Wayland::has_ready_output() && frame_delay <= 0ns) {
			Island::request_redraw(false);

			const float max_dt_ms{max(33.f, 2.f * duration<float, milli>{frame_interval}.count())};
			const auto  now{steady_clock::now()};
			const float dt_ms{
				min(static_cast<float>(duration_cast<microseconds>(now - last).count()) / 1000.0f, max_dt_ms),
			};
			last = now;

			ctx.update(dt_ms * island->animation_scale_);
			// Animation / layout can move nodes under a still pointer (hover changes). Lay out
			// again if callbacks ran so their changes make it into this frame.
			if(ctx.dispatch_events())
				ctx.layout();
			StateManager::sync_surface(dt_ms * island->animation_scale_);
			IdlePills::update(dt_ms * island->animation_scale_);
			Card::update(dt_ms * island->animation_scale_);
			Wayland::set_moving(ctx.is_animating());

			Wayland::invalidate();
			has_stepped = true;
		}

		while(Wayland::begin_output()) {
			Renderer::begin_frame();
			if(Wayland::is_current_live())
				Object::draw(ctx, renderer);
			else if(Card::is_card(Wayland::get_current_output()))
				Object::draw(Card::get_scene(), renderer);
			else if(Object::Context* const scene{IdlePills::get_scene(Wayland::get_current_output())})
				Object::draw(*scene, renderer);
			Renderer::end_frame();
		}

		if(has_stepped) {
			// Opt-in test hook: reclaim NVIDIA compiler pages once the first frame is out.
			static bool has_reclaimed{false};
			if(const char* value{getenv("ANGLAND_NVIDIA_RECLAIM_COMPILER")};
				!has_reclaimed && value && string_view(value) == "1") {
				has_reclaimed = true;
				DriverMemory::release_idle_compiler_pages();
			}
		}

		const bool should_redraw{
			MainLoop::wait(ctx.is_animating() || IdlePills::is_animating() || Card::is_animating() || island->should_redraw_, frame_interval - (steady_clock::now() - last)),
		};
		// Pointer input gathered during the wait; callbacks usually change something visible.
		const bool is_card_handled{Card::dispatch_events()};
		const bool is_handled{ctx.dispatch_events() || is_card_handled};
		Island::request_redraw(should_redraw || is_handled || island->should_redraw_);
	}
}

void apply_config() {
	const auto old{Settings::get_settings()};
	Settings::init();
	const auto& now{Settings::get_settings()};
	const auto& config{Config::get_config()};
	Wayland::set_all_monitors(config.all_monitors);
	Wayland::set_mirrored(config.mirror_monitors);
	CompositorEffects::set_tint(Settings::get_tint()[3]);
	Glass::apply(Settings::get_glass());
	Shortcuts::apply(config.shortcuts);
	Weather::apply_config();
	Plugins::apply_config();
	DeviceView::apply_config();
	NotificationView::apply_config();
	if(old.resting_page_ != now.resting_page_)
		StateManager::set_resting_state(now.resting_page_);
	StateManager::apply_config(old.is_24h_ != now.is_24h_ || old.is_memory_in_bytes_ != now.is_memory_in_bytes_ || old.custom_items_ != now.custom_items_ ||
		old.custom_interval_ != now.custom_interval_ || old.custom_workspaces_ != now.custom_workspaces_ ||
		old.custom_gap_ != now.custom_gap_);
}

void shutdown() {
	Control::shutdown();
	Shortcuts::stop();
	Calendars::shutdown();
	Weather::shutdown();
	Wallpapers::shutdown();
	Launcher::shutdown();
	DeviceView::shutdown();
	NotificationView::shutdown();
	Attention::shutdown();
	Fullscreen::shutdown();
	SysInfoView::shutdown();
	StateManager::stop();
	TimerView::shutdown();
	IdlePills::shutdown();
	Card::shutdown();
	Plugins::shutdown();
	Drop::shutdown();
	SpotifyBridge::shutdown();
	Media::shutdown();
	Privacy::shutdown();
	SysInfo::shutdown();
	WmInfo::stop();
	CompositorEffects::stop();
	Timer::shutdown();
	Session::stop();
	Screens::shutdown();
	Text::shutdown();
	Renderer::shutdown();
	Wayland::shutdown();
}

void select_backend(char** argv) {
	GpuSelect::exec_preferred(GpuSurface::get_backend(), argv);
}

void select_for_wayland() {
	GpuSurface::select_driver();
}

}
