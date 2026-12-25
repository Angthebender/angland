#include "app/fullscreen.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glaze/json/read.hpp>

#include "backend/effects/compositor_effects.hpp"
#include "backend/ipc.hpp"
#include "backend/wayland.hpp"
#include "utils/worker.hpp"

using namespace std;

namespace Fullscreen::Raw {

// Workspaces are matched by name: special ones have one too, and what an id looks like depends on the release.
struct Workspace {
	string name{};
};

struct Monitor {
	string    name{};
	Workspace active{};
	Workspace special{};
};

struct Window {
	Workspace workspace{};
	int       mode{};
};

}

template<>
struct glz::meta<Fullscreen::Raw::Monitor> {
	using T                     = Fullscreen::Raw::Monitor;
	static constexpr auto value = glz::object("name", &T::name, "activeWorkspace", &T::active, "specialWorkspace", &T::special);
};

template<>
struct glz::meta<Fullscreen::Raw::Window> {
	using T                     = Fullscreen::Raw::Window;
	static constexpr auto value = glz::object("workspace", &T::workspace, "fullscreen", &T::mode);
};

namespace {

constexpr int k_real{2}; // bit of "fullscreen"; 1 is maximized

// What can uncover a fullscreen window, or bring it back, without a "fullscreen" event.
constexpr array<string_view, 8> k_moves{"workspacev2", "focusedmonv2", "closewindow", "movewindowv2", "moveworkspacev2",
	"activespecialv2", "monitoraddedv2", "monitorremovedv2"};

struct Answer {
	vector<string> covered{}; // connectors, "DP-1"
	bool           has_any{}; // some window is fullscreen, maybe on a workspace nobody sees
	bool           is_valid{};
};

Utils::Worker  worker{};
vector<string> covered{};
bool           has_any{};
bool           is_asking{};
bool           is_outdated{}; // something changed after the question
void (*listener)(){};

template<typename T>
bool query(string_view command, T& out) {
	const string reply{Ipc::Hyprland::request(command, "Fullscreen")};
	return !reply.empty() && !glz::read<glz::opts{.error_on_unknown_keys = false}>(out, reply);
}

Answer look() {
	vector<Fullscreen::Raw::Window>  windows{};
	vector<Fullscreen::Raw::Monitor> monitors{};
	Answer                           out{};
	if(!query("j/clients", windows))
		return out;
	erase_if(windows, [](const auto& w) { return (w.mode & k_real) == 0; });
	out.has_any = !windows.empty();
	if(out.has_any && !query("j/monitors", monitors))
		return out;
	for(const auto& m : monitors)
		if(ranges::any_of(windows, [&m](const auto& w) {
			   return !w.workspace.name.empty() && (w.workspace.name == m.active.name || w.workspace.name == m.special.name);
		   }))
			out.covered.push_back(m.name);
	out.is_valid = true;
	return out;
}

void ask() {
	if(exchange(is_asking, true)) {
		is_outdated = true;
		return;
	}
	worker.post([](const stop_token&) -> Utils::Worker::Finish {
		return [answer = look()]() mutable {
			is_asking = false;
			if(exchange(is_outdated, false)) {
				ask();
				return;
			}
			if(!answer.is_valid)
				return;
			has_any = answer.has_any;
			if(exchange(covered, std::move(answer.covered)) != covered && listener)
				listener();
		};
	});
}

void on_event(string_view name, string_view) {
	if(name == "fullscreen" || (has_any && ranges::contains(k_moves, name)))
		ask();
}

}

namespace Fullscreen {

void init(void (*arg_listener)()) {
	if(Ipc::Hyprland::get_socket_dir().empty())
		return;
	listener = arg_listener;
	CompositorEffects::add_event_listener(on_event);
	ask();
}

void shutdown() {
	CompositorEffects::remove_event_listener(on_event);
	listener = nullptr;
	worker.stop();
}

bool covers(uint32_t output) {
	return output != 0 && ranges::any_of(covered, [output](const string& name) { return Wayland::find_output(name) == output; });
}

int get_fd() {
	return worker.get_fd();
}

void process() {
	worker.process();
}

}
