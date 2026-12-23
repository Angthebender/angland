#include "app/control.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <format>
#include <print>
#include <string>
#include <utility>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "utils/log.hpp"

using namespace std;

namespace {

int    fd{-1};
string path{};

struct Command {
	string_view name_{};
	string_view help_{};
	void (*run_)(){};
};

void toggle_page(StateType state) {
	const bool is_open{!StateManager::is_hidden() && Island::get_state() == state};
	StateManager::show(is_open ? StateManager::get_resting_state() : state);
}

constexpr array k_commands{
	Command{"show", "bring the island back", [] { StateManager::show(StateManager::get_resting_state()); }},
	Command{"hide", "slide it out of the screen", [] { StateManager::hide(); }},
	Command{"toggle", "hide or show it", [] {
		StateManager::is_hidden() ? StateManager::show(StateManager::get_resting_state()) : StateManager::hide();
	}},
	Command{"music", "open or close the player", [] { toggle_page(StateType::MusicPlayer); }},
	Command{"controls", "open or close Control Center", [] { toggle_page(StateType::ControlCenter); }},
	Command{"wifi", "open or close the Wi-Fi page", [] { toggle_page(StateType::Wifi); }},
	Command{"bluetooth", "open or close the Bluetooth page", [] { toggle_page(StateType::Bluetooth); }},
	Command{"quit", "stop the island", [] { Island::quit(); }},
};

const Command* find_command(string_view name) {
	const auto* const it{ranges::find(k_commands, name, &Command::name_)};
	return it == k_commands.end() ? nullptr : it;
}

bool make_address(sockaddr_un& address) {
	const char* const runtime{getenv("XDG_RUNTIME_DIR")};
	const char* const display{getenv("WAYLAND_DISPLAY")};
	if(!runtime || !*runtime)
		return false;
	string_view name{display && *display ? display : "wayland-0"};
	name.remove_prefix(name.find_last_of('/') + 1); // it may be a full path
	path               = format("{}/angland-{}.sock", runtime, name);
	address.sun_family = AF_UNIX;
	if(path.size() >= sizeof(address.sun_path))
		return false;
	ranges::copy(path, address.sun_path);
	return true;
}

int connect_running() {
	sockaddr_un address{};
	if(!make_address(address))
		return -1;
	const int client{socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)};
	if(client != -1 && connect(client, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == -1) {
		close(client);
		return -1;
	}
	return client;
}

}

namespace Control {

int send(string_view command) {
	if(!find_command(command)) {
		println("Usage: angland [command]\nWithout a command it starts the island.\n");
		for(const Command& c : k_commands)
			println("  {:<10} {}", c.name_, c.help_);
		return command == "help" || command == "--help" || command == "-h" ? EXIT_SUCCESS : EXIT_FAILURE;
	}
	const int client{connect_running()};
	if(client == -1) {
		println(stderr, "angland is not running");
		return EXIT_FAILURE;
	}
	const bool is_sent{::send(client, command.data(), command.size(), 0) == static_cast<ssize_t>(command.size())};
	close(client);
	return is_sent ? EXIT_SUCCESS : EXIT_FAILURE;
}

bool init() {
	if(const int running{connect_running()}; running != -1) {
		close(running);
		return false;
	}
	sockaddr_un address{};
	if(!make_address(address)) {
		Log::logger(Log::LogLevel::Warning, "Control: no usable XDG_RUNTIME_DIR, commands are off");
		return true;
	}
	unlink(path.c_str()); // left by a crash: nothing answered on it
	fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	const mode_t old_mask{umask(0177)};
	const bool   is_bound{fd != -1 && bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0};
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
	array<char, 32> buffer{};
	// Bounded per wakeup, so a flood cannot hold up the frame loop; the rest stays queued.
	for(int i{}; i < 8; ++i) {
		const ssize_t n{recv(fd, buffer.data(), buffer.size(), MSG_TRUNC)};
		if(n < 0)
			return;
		if(static_cast<size_t>(n) > buffer.size())
			continue;
		if(const Command* const command{find_command({buffer.data(), static_cast<size_t>(n)})})
			command->run_();
	}
}

void shutdown() {
	if(fd == -1)
		return;
	close(exchange(fd, -1));
	unlink(path.c_str());
}

}
