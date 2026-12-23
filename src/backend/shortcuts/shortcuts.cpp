#include "backend/shortcuts/shortcuts.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "backend/ipc.hpp"
#include "backend/shortcuts/shortcut.hpp"
#include "backend/wminfo/detect.hpp"
#include "utils/log.hpp"

using namespace std;
using namespace Shortcuts;

namespace {

constexpr string_view k_tag{"Shortcuts"};
// These requests run on the frame loop. Hyprland answers in well under a millisecond; one that does not is stuck.
constexpr auto k_timeout{chrono::milliseconds{150}};

enum class Syntax : uint8_t {
	Unknown,
	Lua,
	Keyword, // a hyprland.conf
};

struct Session {
	string        program_{}; // read once: after an update the running file is "(deleted)"
	vector<Config::Shortcut> source_{}; // the config entries wanted_ was read from
	vector<Entry>            wanted_{};
	vector<Entry> known_{}; // the binds made by this process
	Syntax        syntax_{};
};

Session session{};
bool    is_started{};

enum class Result : uint8_t {
	Ok,
	Refused,
	NoAnswer,
};

Result send(string_view command) {
	const string reply{Ipc::Hyprland::request(command, k_tag, k_timeout)};
	if(reply.empty())
		return Result::NoAnswer;
	return reply.starts_with("ok") ? Result::Ok : Result::Refused;
}

// Sends a request in the syntax this Hyprland takes, which the first answer decides.
Result send(string_view lua, const optional<string>& keyword) {
	Result result{Result::Refused};
	if(session.syntax_ != Syntax::Keyword) {
		result = send(lua);
		if(result == Result::Ok)
			session.syntax_ = Syntax::Lua;
	}
	if(result == Result::Refused && session.syntax_ != Syntax::Lua && keyword) {
		result = send(*keyword);
		if(result == Result::Ok)
			session.syntax_ = Syntax::Keyword;
	}
	return result;
}

void update() {
	const auto began{chrono::steady_clock::now()};
	const auto binds{parse_binds(Ipc::Hyprland::request("j/binds", k_tag, k_timeout))};
	if(!binds) {
		// Without the list nobody knows whose keys they are, so nothing is touched.
		Log::logger(Log::LogLevel::Warning, "Shortcuts: Hyprland does not list its binds, nothing was changed");
		return;
	}

	const Plan plan{make_plan(session.wanted_, session.known_, *binds)};
	session.known_ = session.wanted_;
	const auto forget{[](const Entry& entry) { erase(session.known_, entry); }};
	for(const Entry& entry : plan.conflicts) {
		forget(entry);
		Log::logger(Log::LogLevel::Warning,
			"Shortcuts: {} is already used in Hyprland, `{}` stays without it",
			to_string(entry.chord),
			get_command(entry.action));
	}

	bool is_answered{true};
	const auto run{[&](string_view lua, const optional<string>& keyword, const Chord& chord) {
		if(!is_answered) // one timeout is enough
			return false;
		const Result result{send(lua, keyword)};
		is_answered = result != Result::NoAnswer;
		if(result != Result::Ok)
			Log::logger(Log::LogLevel::Warning, "Shortcuts: Hyprland did not accept a change of {}", to_string(chord));
		return result == Result::Ok;
	}};
	vector<Chord> stuck{};
	for(const Entry& entry : plan.remove_own)
		if(!run(make_lua_unbind_own(entry), nullopt, entry.chord))
			stuck.push_back(entry.chord);
	for(const Chord& chord : plan.remove)
		run(make_lua_unbind(chord), make_keyword_unbind(chord), chord);
	for(const Entry& entry : plan.add)
		// Next to an old bind of ours that would not go, a new one would run the command twice.
		if(ranges::contains(stuck, entry.chord) ||
			!run(make_lua_bind(entry, session.program_), make_keyword_bind(entry, session.program_), entry.chord))
			forget(entry);

	Log::logger(Log::LogLevel::Debug,
		"Shortcuts: {} removed, {} added, {} in conflict, {:.2f} ms",
		plan.remove.size() + plan.remove_own.size(),
		plan.add.size(),
		plan.conflicts.size(),
		chrono::duration<double, milli>{chrono::steady_clock::now() - began}.count());
}

}

namespace Shortcuts {

void start(span<const Config::Shortcut> shortcuts) {
	if(is_started || WmInfo::detect_compositor().compositor != WmInfo::Compositor::Hyprland ||
		Ipc::Hyprland::get_socket_dir().empty())
		return;
	error_code ec{};
	session.program_ = filesystem::read_symlink("/proc/self/exe", ec).string();
	if(ec) {
		Log::logger(Log::LogLevel::Warning, "Shortcuts: cannot tell where this program is: {}", ec.message());
		return;
	}
	is_started = true;
	// Also without any entry: a crashed island may have left some.
	session.source_.assign(shortcuts.begin(), shortcuts.end());
	session.wanted_ = read_entries(shortcuts);
	update();
}

void apply(span<const Config::Shortcut> shortcuts) {
	// Called for every change of the config, most of them about something else.
	if(!is_started || ranges::equal(session.source_, shortcuts))
		return;
	session.source_.assign(shortcuts.begin(), shortcuts.end());
	session.wanted_ = read_entries(shortcuts);
	update();
}

void refresh() {
	if(is_started)
		update();
}

void stop() {
	if(!is_started)
		return;
	session.wanted_.clear();
	update();
	is_started = false;
	session    = {};
}

}
