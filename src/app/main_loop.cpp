#include "app/main_loop.hpp"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include <poll.h>
#include <sys/signalfd.h>
#include <unistd.h>

#include "app/API.hpp"
#include "app/activity.hpp"
#include "app/attention.hpp"
#include "app/fullscreen.hpp"
#include "app/calendars.hpp"
#include "app/plugins.hpp"
#include "app/clock_tools.hpp"
#include "app/control.hpp"
#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "app/views/device_view.hpp"
#include "app/views/notification_view.hpp"
#include "app/launcher.hpp"
#include "app/wallpapers.hpp"
#include "app/weather.hpp"
#include "backend/bluetooth/bluetooth.hpp"
#include "backend/calendar/accounts.hpp"
#include "backend/devices/devices.hpp"
#include "backend/effects/compositor_effects.hpp"
#include "backend/notifications/server.hpp"
#include "backend/privacy/privacy.hpp"
#include "backend/session/session.hpp"
#include "backend/shortcuts/shortcuts.hpp"
#include "backend/sysinfo/sysinfo.hpp"
#include "backend/timer.hpp"
#include "backend/wayland.hpp"
#include "backend/wifi/portal.hpp"
#include "backend/wifi/wifi.hpp"
#include "backend/wminfo/wminfo.hpp"
#include "config/config.hpp"
#include "music/media.hpp"
#include "music/spotify_bridge.hpp"
#include "utils/log.hpp"

#if defined(_DEBUG) || !defined(NDEBUG)
#include <iostream>
#include <string>

#include "command/command.hpp"
#endif

using namespace std;
using namespace std::chrono;

namespace {

int            wayland_fd{-1};
int            signal_fd{-1};
vector<pollfd> fds;

#if defined(_DEBUG) || !defined(NDEBUG)
bool is_stdin_open{true};
#else
// Release builds take no commands; stdin keeps its slot so the fd indices stay fixed.
constexpr bool is_stdin_open{false};
#endif

}

namespace MainLoop {

void init() {
	// Before any thread exists, so all of them inherit the mask and the signals only arrive here.
	sigset_t signals{};
	sigemptyset(&signals);
	sigaddset(&signals, SIGTERM);
	sigaddset(&signals, SIGINT);
	sigaddset(&signals, SIGHUP);
	if(sigprocmask(SIG_BLOCK, &signals, nullptr) == -1 ||
		(signal_fd = signalfd(-1, &signals, SFD_NONBLOCK | SFD_CLOEXEC)) == -1)
		Log::fatal("Failed to set up signal handling: {}", strerror(errno));
}

bool wait(bool is_animating, nanoseconds frame_delay) {
	if(wayland_fd == -1) {
		wayland_fd = Wayland::get_wayland_fd();
		if(wayland_fd == -1)
			Log::fatal("Failed to get Wayland file descriptor");
	}

	const short wayland_events{Wayland::prepare_events()};

	fds.clear();
	fds.push_back({.fd = wayland_fd, .events = wayland_events, .revents = 0});
	fds.push_back({.fd = Timer::get_timer_fd(), .events = POLLIN, .revents = 0});
	// A negative fd is ignored by poll and keeps the slot layout fixed.
	fds.push_back({.fd = is_stdin_open ? STDIN_FILENO : -1, .events = POLLIN, .revents = 0});
	fds.push_back({.fd = SysInfo::get_fd(), .events = POLLIN, .revents = 0});
	fds.push_back({.fd = WmInfo::get_fd(), .events = POLLIN, .revents = 0});
	fds.push_back(Wifi::get_poll_fd());
	fds.push_back(Bluetooth::get_poll_fd());
	fds.push_back({.fd = CompositorEffects::get_fd(), .events = POLLIN, .revents = 0});
	fds.push_back({.fd = Control::get_fd(), .events = POLLIN, .revents = 0});
	fds.push_back({.fd = signal_fd, .events = POLLIN, .revents = 0});
	fds.push_back({.fd = Config::watch(), .events = POLLIN, .revents = 0});
	fds.push_back({.fd = Privacy::get_fd(), .events = POLLIN, .revents = 0});
	fds.push_back({.fd = ClockTools::get_fd(), .events = POLLIN, .revents = 0});
	fds.push_back({.fd = Wallpapers::get_fd(), .events = POLLIN, .revents = 0});
	fds.push_back({.fd = NotificationView::get_fd(), .events = POLLIN, .revents = 0});
	fds.push_back({.fd = Attention::get_fd(), .events = POLLIN, .revents = 0});
	fds.push_back(Notifications::get_poll_fd());
	fds.push_back({.fd = Fullscreen::get_fd(), .events = POLLIN, .revents = 0});
	fds.push_back({.fd = ActivityMonitor::get_fd(), .events = POLLIN, .revents = 0});
	fds.push_back(Wifi::Portal::get_poll_fd());
	fds.push_back(Session::get_poll_fd());
	fds.push_back({.fd = Launcher::get_fd(), .events = POLLIN, .revents = 0});
	const size_t media_begin{fds.size()};
	Media::append_poll_fds(fds);
	const size_t media_end{fds.size()};
	SpotifyBridge::append_poll_fds(fds);
	const size_t bridge_end{fds.size()};
	Calendars::append_poll_fds(fds);
	const size_t calendars_end{fds.size()};
	Weather::append_poll_fds(fds);
	const size_t weather_end{fds.size()};
	Devices::append_poll_fds(fds);
	const size_t devices_end{fds.size()};
	Plugins::append_poll_fds(fds);

	optional<nanoseconds> timeout{};
	if(is_animating)
		timeout = frame_delay > 0ns ? frame_delay : nanoseconds{16ms};
	// Swapping buffers reads the socket too, so a frame callback or a new surface may be here already.
	if(Wayland::has_pending_work(is_animating))
		timeout = max(frame_delay, nanoseconds{0ns});
	const auto media_deadline{Media::get_next_deadline()};
	const auto calendar_deadline{Calendars::get_next_deadline()};
	const auto weather_deadline{Weather::get_next_deadline()};
	const auto device_deadline{Devices::get_next_deadline()};
	const auto plugin_deadline{Plugins::get_next_deadline()};
	const auto wifi_deadline{Wifi::get_next_deadline()};
	const auto bluetooth_deadline{Bluetooth::get_next_deadline()};
	const auto session_deadline{Session::get_next_deadline()};
	for(const auto& deadline : {session_deadline, media_deadline, calendar_deadline, weather_deadline, device_deadline, plugin_deadline, wifi_deadline, bluetooth_deadline}) {
		if(!deadline)
			continue;
		const nanoseconds left{max(nanoseconds{*deadline - steady_clock::now()}, 0ns)};
		timeout = timeout ? min(*timeout, left) : left;
	}

	timespec        ts{};
	const timespec* ts_ptr{};
	if(timeout) {
		const auto secs{duration_cast<seconds>(*timeout)};
		ts     = {.tv_sec = secs.count(), .tv_nsec = (*timeout - secs).count()};
		ts_ptr = &ts;
	}

	int result{};
	do {
		result = ppoll(fds.data(), fds.size(), ts_ptr, nullptr);
	} while(result == -1 && errno == EINTR);

	if(result == -1) {
		Wayland::cancel_events();
		Log::fatal("poll failed: {}", strerror(errno));
	}

	Wayland::handle_events(fds[0].revents);

	if(fds[1].revents & (POLLERR | POLLHUP | POLLNVAL)) {
		Log::fatal("Timer fd poll error: {}", fds[1].revents);
	}

	{
		const span<const pollfd> media_fds{fds.begin() + static_cast<ptrdiff_t>(media_begin), fds.begin() + static_cast<ptrdiff_t>(media_end)};
		if(const bool is_ready{ranges::any_of(media_fds, [](const pollfd& p) { return p.revents != 0; })};
			is_ready || (media_deadline && steady_clock::now() >= *media_deadline))
			Media::process(media_fds);
	}

	{
		if(const span<const pollfd> bridge_fds{fds.begin() + static_cast<ptrdiff_t>(media_end),
			   fds.begin() + static_cast<ptrdiff_t>(bridge_end)};
			ranges::any_of(bridge_fds, [](const pollfd& p) { return p.revents != 0; }))
			SpotifyBridge::process(bridge_fds);
	}

	{
		const span<const pollfd> calendar_fds{
			fds.begin() + static_cast<ptrdiff_t>(bridge_end), fds.begin() + static_cast<ptrdiff_t>(calendars_end)};
		if(ranges::any_of(calendar_fds, [](const pollfd& p) { return p.revents != 0; }) ||
			(calendar_deadline && steady_clock::now() >= *calendar_deadline))
			Calendars::process(calendar_fds);
	}

	{
		const span<const pollfd> weather_fds{fds.begin() + static_cast<ptrdiff_t>(calendars_end), fds.begin() + static_cast<ptrdiff_t>(weather_end)};
		if(ranges::any_of(weather_fds, [](const pollfd& p) { return p.revents != 0; }) ||
			(weather_deadline && steady_clock::now() >= *weather_deadline))
			Weather::process(weather_fds);
	}

	{
		const span<const pollfd> device_fds{fds.begin() + static_cast<ptrdiff_t>(weather_end), fds.begin() + static_cast<ptrdiff_t>(devices_end)};
		if(ranges::any_of(device_fds, [](const pollfd& p) { return p.revents != 0; }) ||
			(device_deadline && steady_clock::now() >= *device_deadline))
			Devices::process(device_fds);
	}

	{
		const span<const pollfd> plugin_fds{fds.begin() + static_cast<ptrdiff_t>(devices_end), fds.end()};
		if(ranges::any_of(plugin_fds, [](const pollfd& p) { return p.revents != 0; }) ||
			(plugin_deadline && steady_clock::now() >= *plugin_deadline))
			Plugins::process();
	}

	if(fds[3].revents & POLLIN)
		SysInfo::process();

	if(fds[4].revents != 0)
		WmInfo::process();

	if(fds[5].revents != 0 || (wifi_deadline && steady_clock::now() >= *wifi_deadline))
		Wifi::process();

	if(fds[6].revents != 0 || (bluetooth_deadline && steady_clock::now() >= *bluetooth_deadline))
		Bluetooth::process();

	if(fds[7].revents != 0 && CompositorEffects::process()) {
		StateManager::refresh_zone();
		Shortcuts::refresh();
	}

	if(fds[8].revents & POLLIN)
		Control::process();

	if(fds[9].revents & POLLIN) {
		Island::quit();
		return false;
	}

	if(fds[10].revents & POLLIN) {
		if(Config::reload())
			Api::apply_config();
		if(Config::take_change(Accounts::k_file_name))
			Calendars::reload();
		if(Config::take_change(Devices::k_file_name))
			DeviceView::apply_config();
	}

	if(fds[11].revents & POLLIN)
		Privacy::process();

	if(fds[12].revents & POLLIN)
		ClockTools::process();

	if(fds[13].revents & POLLIN)
		Wallpapers::process();

	if(fds[14].revents & POLLIN)
		NotificationView::process();

	if(fds[15].revents & POLLIN)
		Attention::process();

	if(fds[16].revents != 0)
		Notifications::process();

	if(fds[19].revents != 0)
		Wifi::Portal::process();

	if(fds[20].revents != 0 || (session_deadline && steady_clock::now() >= *session_deadline))
		Session::process();

	if(fds[21].revents & POLLIN)
		Launcher::process();

	if(fds[17].revents & POLLIN)
		Fullscreen::process();

	if(fds[18].revents & POLLIN)
		ActivityMonitor::process();

	if(fds[1].revents & POLLIN) {
		Timer::handle_events();
		return true;
	}

#if defined(_DEBUG) || !defined(NDEBUG)
	if(fds[2].revents & (POLLIN | POLLHUP | POLLERR)) {
		string cmd{};
		if(getline(cin, cmd))
			Command::handle_command(cmd);
		else
			is_stdin_open = false;
	}
#endif

	const bool should_redraw{Wayland::get_wayland_redraw()};
	// A timeout only means "next animation frame" or a media deadline; the
	// latter does not need a frame by itself.
	return should_redraw || is_animating;
}

}
