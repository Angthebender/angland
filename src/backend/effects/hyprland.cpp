#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <format>
#include <string>
#include <string_view>

#include <fcntl.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>

#include "backend/ipc.hpp"
#include "backend/wayland.hpp"
#include "backend/effects/backend.hpp"
#include "utils/log.hpp"
#include "utils/memory.hpp"

using namespace std;
using CompositorEffects::Detail::Event;

namespace {


string socket_dir{}; // "$XDG_RUNTIME_DIR/hypr/$HYPRLAND_INSTANCE_SIGNATURE/"
int    event_fd{-1};
string line_buffer{};
string focused_monitor{};

using Utils::release;

int connect_socket(string_view name) {
	return Ipc::connect_unix(format("{}{}", socket_dir, name), "Hyprland effects");
}

string request(string_view command) {
	return Ipc::Hyprland::request(command, "Hyprland effects");
}

[[nodiscard]] bool is_ok(string_view reply) {
	return reply.starts_with("ok");
}

bool start() {
	if(event_fd != -1)
		return true;

	socket_dir = Ipc::Hyprland::get_socket_dir();
	if(socket_dir.empty()) {
		Log::logger(Log::LogLevel::Warning, "Hyprland effects: XDG_RUNTIME_DIR or HYPRLAND_INSTANCE_SIGNATURE is not set");
		return false;
	}

	// Connect before the first rule so a reload in between is not missed.
	event_fd = connect_socket(".socket2.sock");
	if(event_fd == -1) {
		release(socket_dir);
		return false;
	}
	if(const int flags{fcntl(event_fd, F_GETFL)}; flags == -1 || fcntl(event_fd, F_SETFL, flags | O_NONBLOCK) == -1) {
		Log::logger(Log::LogLevel::Warning, "Hyprland effects: cannot make the event socket non-blocking: {}", strerror(errno));
		close(event_fd);
		event_fd = -1;
		release(socket_dir);
		return false;
	}
	// "monitor": "DP-1" in the active workspace.
	const string           reply{request("j/activeworkspace")};
	constexpr string_view  k_key{"\"monitor\": \""};
	if(const auto at{reply.find(k_key)}; at != string::npos)
		focused_monitor = reply.substr(at + k_key.size(), reply.find('"', at + k_key.size()) - at - k_key.size());
	return true;
}

void stop() {
	if(event_fd != -1)
		close(event_fd);
	event_fd = -1;
	release(socket_dir);
	release(line_buffer);
	release(focused_monitor);
}

int get_fd() {
	return event_fd;
}

Event process() {
	if(event_fd == -1)
		return Event::None;

	array<char, 4096> buf{};
	bool              is_closed{};
	while(true) {
		const ssize_t n{read(event_fd, buf.data(), buf.size())};
		if(n > 0) {
			line_buffer.append(buf.data(), static_cast<size_t>(n));
			continue;
		}
		if(n == -1 && errno == EINTR)
			continue;
		if(n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK))
			break;
		is_closed = true;
		break;
	}

	Event  event{};
	size_t begin{};
	for(size_t end; (end = line_buffer.find('\n', begin)) != string::npos; begin = end + 1) {
		constexpr string_view k_focused{"focusedmonv2>>"};
		const string_view     line{string_view{line_buffer}.substr(begin, end - begin)};
		if(line.starts_with("configreloaded>>"))
			event = Event::Reapply;
		else if(line.starts_with(k_focused)) // "DP-1,3"
			focused_monitor = line.substr(k_focused.size(), line.rfind(',') - k_focused.size());
		if(const auto at{line.find(">>")}; at != string_view::npos)
			CompositorEffects::Detail::tell(line.substr(0, at), line.substr(at + 2));
	}
	line_buffer.erase(0, begin);
	if(line_buffer.size() > Ipc::k_hyprland_max_line)
		line_buffer.clear();

	if(is_closed) {
		Log::logger(Log::LogLevel::Warning, "Hyprland effects: event socket closed");
		return Event::Closed;
	}
	return event;
}

bool apply(float threshold) {
	// Hyprland 0.54+ with a Lua config: a named rule, so sending it again updates it in place.
	string reply{request(format(R"_(eval hl.layer_rule({{ name = "angland", match = {{ namespace = "^{}$" }}, ignore_alpha = {:.3f}, no_anim = true }}))_",
		Wayland::k_layer_namespace,
		threshold))};
	if(is_ok(reply))
		return true;
	if(reply.empty())
		return false;

	// hyprlang config, with the match: rule syntax of 0.53 and the older positional one.
	reply = request(format("keyword layerrule match:namespace ^{}$, ignore_alpha {:.3f}", Wayland::k_layer_namespace, threshold));
	if(is_ok(reply))
		return true;
	reply = request(format("keyword layerrule ignorealpha {:.3f},^({})$", threshold, Wayland::k_layer_namespace));
	if(is_ok(reply))
		return true;

	Log::logger(Log::LogLevel::Warning, "Hyprland effects: no layer rule syntax accepted, last reply: {}", reply);
	return false;
}

int get_window_gap() {
	// "css gap data: 20 20 20 20", top first; older releases answer "int: 20" first.
	const string reply{request("getoption general:gaps_out")};
	for(const string_view label : {"css gap data: ", "custom type: ", "int: "}) {
		const auto at{reply.find(label)};
		if(at == string::npos)
			continue;
		int               value{};
		const char* const begin{reply.data() + at + label.size()};
		if(const auto result{from_chars(begin, reply.data() + reply.size(), value)}; result.ec == errc{})
			return clamp(value, 0, 200);
	}
	return 0;
}

string_view get_focused_monitor() {
	return focused_monitor;
}

constexpr CompositorEffects::Detail::Backend k_backend{
	.start_   = start,
	.stop_    = stop,
	.get_fd_  = get_fd,
	.process_ = process,
	.apply_   = apply,
	.get_window_gap_ = get_window_gap,
	.get_focused_monitor_ = get_focused_monitor,
};

}

namespace CompositorEffects::Detail {

const Backend& hyprland_backend() {
	return k_backend;
}

}
