#include "app/attention.hpp"

#include <algorithm>
#include <array>
#include <bitset>
#include <charconv>
#include <format>
#include <functional>
#include <utility>
#include <vector>

#include <glaze/json/read.hpp>

#include "backend/effects/compositor_effects.hpp"
#include "backend/ipc.hpp"
#include "backend/notifications/message.hpp"
#include "backend/wminfo/wminfo.hpp"
#include "utils/worker.hpp"

using namespace std;

namespace Attention::Raw {

struct Workspace {
	int32_t id{};
};

struct Window {
	string    address{};
	string    class_name{};
	string    initial_class{};
	Workspace workspace{};
	int32_t   focus_order{};
};

}

template<>
struct glz::meta<Attention::Raw::Window> {
	using T                     = Attention::Raw::Window;
	static constexpr auto value = glz::object("address", &T::address, "class", &T::class_name, "initialClass", &T::initial_class,
		"workspace", &T::workspace, "focusHistoryID", &T::focus_order);
};

namespace {

using Attention::Raw::Window;
using Attention::Raw::Workspace;

constexpr string_view k_tag{"Attention"};

Utils::Worker                           worker{};
bitset<WmInfo::k_workspace_count + 1>   wanted{}; // by workspace id
void (*listener)(){};

void set_wanted(int32_t id, bool is_wanted) {
	if(id < 1 || id > WmInfo::k_workspace_count || wanted[static_cast<size_t>(id)] == is_wanted)
		return;
	wanted[static_cast<size_t>(id)] = is_wanted;
	if(listener)
		listener();
}

template<typename T>
bool query(string_view command, T& out) {
	const string reply{Ipc::Hyprland::request(command, k_tag)};
	return !reply.empty() && !glz::read<glz::opts{.error_on_unknown_keys = false}>(out, reply);
}

using Matcher = move_only_function<bool(const Window&) const>;

/// @brief Finds the window used last among those that match; empty address if there is none.
Window find_window(const Matcher& is_match) {
	vector<Window> windows{};
	if(!query("j/clients", windows))
		return {};
	Window* best{};
	for(Window& w : windows)
		if(is_match(w) && (!best || w.focus_order < best->focus_order))
			best = &w;
	return best ? std::move(*best) : Window{};
}

Matcher match_app(string app_id, string app_name) {
	return [app_id = std::move(app_id), app_name = std::move(app_name)](const Window& w) {
		return Notifications::is_same_app(w.class_name, app_id, app_name) ||
			Notifications::is_same_app(w.initial_class, app_id, app_name);
	};
}

void mark(Matcher is_match) {
	worker.post([is_match = std::move(is_match)](const stop_token&) -> Utils::Worker::Finish {
		const Window window{find_window(is_match)};
		Workspace    here{};
		if(window.address.empty() || !query("j/activeworkspace", here) || here.id == window.workspace.id)
			return {};
		return [id = window.workspace.id] { set_wanted(id, true); };
	});
}

int32_t read_id(string_view text) {
	int32_t id{};
	from_chars(text.data(), text.data() + text.size(), id);
	return id;
}

void on_event(string_view name, string_view data) {
	if(name == "urgent")
		mark([address = "0x" + string{data}](const Window& w) { return w.address == address; });
	else if(name == "workspacev2" || name == "destroyworkspacev2") // "3,name"
		set_wanted(read_id(data), false);
	else if(name == "focusedmonv2") // "DP-1,3"
		set_wanted(read_id(data.substr(data.rfind(',') + 1)), false);
}

}

namespace Attention {

void init(void (*arg_listener)()) {
	listener = arg_listener;
	CompositorEffects::add_event_listener(on_event);
}

void shutdown() {
	CompositorEffects::remove_event_listener(on_event);
	listener = nullptr;
	worker.stop();
}

bool is_wanted(int32_t workspace) {
	return workspace >= 1 && workspace <= WmInfo::k_workspace_count && wanted[static_cast<size_t>(workspace)];
}

void add_app(string app_id, string app_name) {
	if(!Ipc::Hyprland::get_socket_dir().empty())
		mark(match_app(std::move(app_id), std::move(app_name)));
}

void focus_app(string app_id, string app_name) {
	if(Ipc::Hyprland::get_socket_dir().empty())
		return;
	worker.post([is_match = match_app(std::move(app_id), std::move(app_name))](const stop_token&) -> Utils::Worker::Finish {
		const Window window{find_window(is_match)};
		// What the compositor sent goes back into a command: only a plain number.
		if(!window.address.starts_with("0x") || window.address.find_first_not_of("0123456789abcdef", 2) != string::npos)
			return {};
		// A Lua config first, then the older one.
		if(!Ipc::Hyprland::request(format("dispatch hl.dsp.focus({{window=\"address:{}\"}})", window.address), k_tag).starts_with("ok"))
			static_cast<void>(Ipc::Hyprland::request(format("dispatch focuswindow address:{}", window.address), k_tag));
		return {};
	});
}

int get_fd() {
	return worker.get_fd();
}

void process() {
	worker.process();
}

}
