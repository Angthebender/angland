#include "app/control.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <optional>
#include <print>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include "app/clock_math.hpp"
#include "app/clock_tools.hpp"
#include "app/island.hpp"
#include "app/plugins.hpp"
#include "app/state_manager.hpp"
#include "app/views/power_view.hpp"
#include "app/views/timer_view.hpp"
#include "backend/calendar/ics.hpp"
#include "backend/devices/devices.hpp"
#include "backend/ipc.hpp"
#include "backend/privacy/privacy.hpp"
#include "utils/log.hpp"
#include "utils/pinned_env.hpp"

using namespace std;

namespace {

int    fd{-1};
string path{};

struct Command {
	string_view name_{};
	string_view help_{};
	void (*run_)(string_view argument){};
	bool (*is_valid_)(string_view argument){}; // without it the command takes no argument
};

bool is_valid(const Command& command, string_view argument) {
	return command.is_valid_ ? command.is_valid_(argument) : argument.empty();
}

void open_timer(TimerView::Tab tab) {
	if(TimerView::is_alerting()) {
		ClockTools::stop_countdown();
		return;
	}
	const bool is_open{StateManager::is_timer_open() && TimerView::get_tab() == tab};
	TimerView::select(tab);
	if(!is_open)
		StateManager::follow_focus();
	if(is_open)
		StateManager::close_timer();
	else if(!StateManager::is_timer_open())
		StateManager::open_timer();
}

void run_timer(string_view argument) {
	if(argument.empty())
		open_timer(TimerView::Tab::Timer);
	else if(argument == "pause")
		ClockTools::toggle_countdown();
	else if(argument == "stop")
		ClockTools::stop_countdown();
	else if(const auto length{ClockMath::parse_length(argument)})
		ClockTools::start_countdown(*length);
}

bool is_timer_argument(string_view argument) {
	return argument.empty() || argument == "pause" || argument == "stop" || ClockMath::parse_length(argument);
}

void run_stopwatch(string_view argument) {
	if(argument.empty())
		open_timer(TimerView::Tab::Stopwatch);
	else if(argument == "start")
		ClockTools::start_stopwatch();
	else if(argument == "stop")
		ClockTools::pause_stopwatch();
	else if(argument == "reset")
		ClockTools::reset_stopwatch();
}

bool is_stopwatch_argument(string_view argument) {
	return argument.empty() || argument == "start" || argument == "stop" || argument == "reset";
}

void toggle_page(StateType state) {
	const bool is_open{!StateManager::is_hidden() && Island::get_state() == state};
	if(!is_open)
		StateManager::follow_focus();
	StateManager::show(is_open ? StateManager::get_resting_state() : state);
}

void run_blackout(string_view) {
	if(StateManager::is_hidden() || Island::get_state() != StateType::Power) {
		StateManager::follow_focus();
		StateManager::show(StateType::Power);
	}
	PowerView::darken();
}

struct DeviceArgument {
	optional<Devices::Kind> kind_{}; // none for all of them
	string_view             name_{};
	optional<uint8_t>       battery_{};
	bool                    is_connected_{true};
};

string_view take_word(string_view& text) {
	const auto        space{text.find(' ')};
	const string_view word{text.substr(0, space)};
	text = space == string_view::npos ? string_view{} : text.substr(space + 1);
	return word;
}

// "airpods-pro 80 Name of it", "airpods-pro off", "all"
optional<DeviceArgument> read_device(string_view argument) {
	DeviceArgument    out{};
	const string_view kind{take_word(argument)};
	out.kind_ = Devices::find_kind(kind);
	if(!out.kind_ && kind != "all")
		return {};
	string_view       rest{argument};
	const string_view next{take_word(rest)};
	uint8_t           percent{};
	if(next == "off") {
		out.is_connected_ = false;
		argument          = rest;
	} else if(const auto [end, error]{from_chars(next.data(), next.data() + next.size(), percent)};
		error == errc{} && end == next.data() + next.size() && percent <= 100) {
		out.battery_ = percent;
		argument     = rest;
	}
	out.name_ = argument;
	return out;
}

void run_device(string_view argument) {
	const auto wanted{read_device(argument)};
	if(!wanted)
		return;
	for(size_t i{}; i < Devices::k_kind_count; ++i) {
		const auto kind{static_cast<Devices::Kind>(i)};
		if(wanted->kind_ && wanted->kind_ != kind)
			continue;
		if(wanted->is_connected_)
			Devices::fake_connect(kind, wanted->name_, wanted->battery_);
		else
			Devices::fake_disconnect(kind, wanted->name_);
	}
}

constexpr array k_commands{
	Command{"show", "bring the island back", [](string_view) { StateManager::follow_focus(); StateManager::show(StateManager::get_resting_state()); }},
	Command{"hide", "slide it out of the screen", [](string_view) { StateManager::hide(); }},
	Command{"toggle", "hide or show it", [](string_view) {
		StateManager::is_hidden() ? StateManager::show(StateManager::get_resting_state()) : StateManager::hide();
	}},
	Command{"glance", "switch the pill between the time and Glance", [](string_view) { StateManager::toggle_glance(); }},
	Command{"apps", "open or close the apps: type to find one, or a sum to see its answer", [](string_view) { toggle_page(StateType::Apps); }},
	Command{"music", "open or close the player", [](string_view) { toggle_page(StateType::MusicPlayer); }},
	Command{"controls", "open or close Control Center", [](string_view) { toggle_page(StateType::ControlCenter); }},
	Command{"wifi", "open or close the Wi-Fi page", [](string_view) { toggle_page(StateType::Wifi); }},
	Command{"bluetooth", "open or close the Bluetooth page", [](string_view) { toggle_page(StateType::Bluetooth); }},
	Command{"activity", "open or close what uses CPU and memory", [](string_view) { toggle_page(StateType::Activity); }},
	Command{"inbox", "open or close the list of notifications", [](string_view) { toggle_page(StateType::Inbox); }},
	Command{"sound", "open or close the Sound page: volume, output and microphone", [](string_view) { toggle_page(StateType::Sound); }},
	Command{"timer", "open or close the timer; `timer 5m`, `1h30m`, `90s` or `10` (minutes) starts one,\n"
		"             `timer pause` pauses or goes on, `timer stop` ends it", run_timer, is_timer_argument},
	Command{"stopwatch", "open or close the stopwatch; also `stopwatch start`, `stop` and `reset`", run_stopwatch, is_stopwatch_argument},
	Command{"calendar", "open or close the calendar", [](string_view) { toggle_page(StateType::Calendar); }},
	Command{"weather", "open or close the weather", [](string_view) { toggle_page(StateType::Weather); }},
	Command{"wallpaper", "open or close the wallpapers", [](string_view) { toggle_page(StateType::Wallpaper); }},
	Command{"power", "open or close the power menu: black screen, sleep, hibernate, restart, shut down", [](string_view) { toggle_page(StateType::Power); }},
	Command{"blackout", "turn the monitors off and nothing else; any key or movement brings them back", run_blackout},
	Command{"tools", "show the page of tools in the pill", [](string_view) {
		StateManager::follow_focus();
		StateManager::show(StateType::Tools);
	}},
	Command{"device", "pretend that a device connects, to see its icon: `device airpods-pro`, with a battery\n"
		"             `device airpods-pro 80`, and `device airpods-pro off` for the end; or `device all`.\n"
		"             Icons: airpods airpods-3 airpods-4 airpods-pro airpods-pro-3 airpods-max earbuds headphones\n"
		"             headset speaker xbox playstation gamepad keyboard mouse magic-mouse magic-trackpad\n"
		"             phone iphone ipad drive device",
		run_device, [](string_view argument) { return read_device(argument).has_value(); }},
	Command{"plugins", "read the plugins again, after changing one", [](string_view) { Plugins::apply_config(); }},
	Command{"mic", "mute or unmute the microphone", [](string_view) { Privacy::toggle_mic_mute(); }},
	Command{"quit", "stop the island", [](string_view) { Island::quit(); }},
};

/// @brief Starts a program of its own that outlives the island; returns 0 or an errno value. A foreign one gets none of what we set
/// for ourselves, and cannot repeat its arguments in our log.
int spawn(vector<string> words, bool is_foreign, const string& folder = {}) {
	const auto to_pointers = [](vector<string>& texts) {
		vector<char*> out{};
		for(string& text : texts)
			out.push_back(text.data());
		out.push_back(nullptr);
		return out;
	};
	vector<string>      variables{is_foreign ? Utils::get_clean_env() : vector<string>{}};
	const vector<char*> arguments{to_pointers(words)};
	const vector<char*> environment{to_pointers(variables)};

	posix_spawn_file_actions_t files{};
	posix_spawn_file_actions_init(&files);
	if(is_foreign) {
		posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
		for(const int out : {STDOUT_FILENO, STDERR_FILENO})
			posix_spawn_file_actions_addopen(&files, out, "/dev/null", O_WRONLY, 0);
	}
	if(!folder.empty())
		posix_spawn_file_actions_addchdir_np(&files, folder.c_str());
	posix_spawnattr_t attributes{};
	posix_spawnattr_init(&attributes);
	// The island blocks the signals it reads through its signalfd; a child would keep them blocked.
	sigset_t none{};
	sigemptyset(&none);
	posix_spawnattr_setsigmask(&attributes, &none);
	posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSID);
	// Earlier ones were our children too; collect those that have ended.
	static vector<pid_t> children{};
	erase_if(children, [](pid_t child) { return waitpid(child, nullptr, WNOHANG) != 0; });
	pid_t     child{};
	const int error{posix_spawnp(&child, words.front().c_str(), &files, &attributes, arguments.data(), is_foreign ? environment.data() : environ)};
	if(error == 0)
		children.push_back(child);
	posix_spawnattr_destroy(&attributes);
	posix_spawn_file_actions_destroy(&files);
	return error;
}

const Command* find_command(string_view name) {
	const auto* const it{ranges::find(k_commands, name, &Command::name_)};
	return it == k_commands.end() ? nullptr : it;
}

}

namespace Control {

int send(const string_view command) {
	const auto           space{command.find(' ')};
	const string_view    name{command.substr(0, space)};
	const Command* const known{find_command(name)};
	if(!known) {
		println("Usage: angland [command]\nWithout a command it starts the island in the background.\n");
		println("  {:<10} {}", "settings", "open the settings window");
		println("  {:<10} {}", "run", "start in this terminal and show its messages");
		for(const Command& c : k_commands)
			println("  {:<10} {}", c.name_, c.help_);
		return name == "help" || name == "--help" || name == "-h" ? EXIT_SUCCESS : EXIT_FAILURE;
	}
	if(space != string_view::npos)
		if(const string_view argument{command.substr(space + 1)}; argument.empty() || !is_valid(*known, argument)) {
			println(stderr, "`{}` does not understand \"{}\"\n{}: {}", name, argument, name, known->help_);
			return EXIT_FAILURE;
		}
	const int client{Ipc::Island::connect_running()};
	if(client == -1) {
		println(stderr, "angland is not running");
		return EXIT_FAILURE;
	}
	const bool is_sent{::send(client, command.data(), command.size(), 0) == static_cast<ssize_t>(command.size())};
	close(client);
	return is_sent ? EXIT_SUCCESS : EXIT_FAILURE;
}

bool is_running() {
	const int running{Ipc::Island::connect_running()};
	if(running == -1)
		return false;
	close(running);
	return true;
}

int start_in_background() {
	if(is_running()) {
		println("Angland is already running. `angland help` lists what you can do.");
		return EXIT_SUCCESS;
	}
	const char* const runtime{getenv("XDG_RUNTIME_DIR")};
	const string      log{format("{}/angland.log", runtime && *runtime ? runtime : "/tmp")};
	const pid_t       child{fork()};
	if(child == -1) {
		println(stderr, "Cannot start: {}", strerror(errno));
		return EXIT_FAILURE;
	}
	if(child == 0) {
		setsid();
		const int in{open("/dev/null", O_RDONLY)};
		const int out{open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600)};
		dup2(in, STDIN_FILENO);
		dup2(out == -1 ? in : out, STDOUT_FILENO);
		dup2(out == -1 ? in : out, STDERR_FILENO);
		return k_go_on;
	}
	// It is up once it has answered for a moment; a missing display or GPU ends it sooner.
	for(int i{}, answered{}; i < 100 && answered < 15; ++i) {
		int status{};
		if(waitpid(child, &status, WNOHANG) == child) {
			println(stderr, "Angland could not start. Details: {}", log);
			return EXIT_FAILURE;
		}
		answered += is_running();
		this_thread::sleep_for(chrono::milliseconds{20});
	}
	println("Angland is running. `angland settings` opens its settings, `angland quit` stops it.");
	return EXIT_SUCCESS;
}

void open_settings(string_view page) {
	// Next to this program, so a build that is not installed opens its own.
	error_code ec{};
	const auto here{filesystem::read_symlink("/proc/self/exe", ec).parent_path() / "angland-settings"};
	const string program{!ec && filesystem::exists(here, ec) ? here.string() : string{"angland-settings"}};
	if(const int error{spawn(page.empty() ? vector{program} : vector{program, string{page}}, false)}; error != 0)
		Log::logger(Log::LogLevel::Error, "Control: cannot open the settings: {}", strerror(error));
}

void open_sign_in() {
	// Any plain http page does: the network answers it with its own. An https one could not be redirected.
	constexpr const char* k_page{"http://nmcheck.gnome.org/"};
	if(const int error{spawn({"xdg-open", k_page}, true)}; error != 0)
		Log::logger(Log::LogLevel::Error, "Control: cannot open the browser: {}", strerror(error));
}

void open_link(string_view link) {
	if(!Ics::is_safe_link(link))
		return;
	if(const int error{spawn({"xdg-open", string{link}}, true)}; error != 0)
		Log::logger(Log::LogLevel::Error, "Control: cannot open the browser: {}", strerror(error));
}

int launch(vector<string> words, const string& folder) {
	if(words.empty())
		return EINVAL;
	const char* const home{getenv("HOME")};
	error_code        ec{};
	return spawn(std::move(words), true, filesystem::is_directory(folder, ec) ? folder : home ? home : "/");
}

bool init() {
	if(const int running{Ipc::Island::connect_running()}; running != -1) {
		close(running);
		return false;
	}
	const auto address{Ipc::Island::get_address()};
	if(!address) {
		Log::logger(Log::LogLevel::Warning, "Control: no usable XDG_RUNTIME_DIR, commands are off");
		return true;
	}
	path = address->sun_path;
	unlink(path.c_str()); // left by a crash: nothing answered on it
	fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	const mode_t old_mask{umask(0177)};
	const bool   is_bound{fd != -1 && bind(fd, reinterpret_cast<const sockaddr*>(&*address), sizeof(*address)) == 0};
	umask(old_mask);
	if(!is_bound) {
		Log::logger(Log::LogLevel::Warning, "Control: cannot open {}: {}", path, strerror(errno));
		if(fd != -1)
			close(exchange(fd, -1));
	}
	return true;
}

int get_fd() {
	return fd;
}

void process() {
	array<char, 128> buffer{};
	// Bounded per wakeup, so a flood cannot hold up the frame loop; the rest stays queued.
	for(int i{}; i < 8; ++i) {
		const ssize_t n{recv(fd, buffer.data(), buffer.size(), MSG_TRUNC)};
		if(n < 0)
			return;
		if(static_cast<size_t>(n) > buffer.size())
			continue;
		const string_view text{buffer.data(), static_cast<size_t>(n)};
		const auto        space{text.find(' ')};
		const string_view argument{space == string_view::npos ? string_view{} : text.substr(space + 1)};
		if(const Command* const command{find_command(text.substr(0, space))}; command && is_valid(*command, argument))
			command->run_(argument);
	}
}

void shutdown() {
	if(fd == -1)
		return;
	close(exchange(fd, -1));
	unlink(path.c_str());
}

}
