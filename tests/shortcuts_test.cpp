#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <mutex>
#include <print>
#include <string>
#include <source_location>
#include <thread>
#include <utility>
#include <vector>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "backend/shortcuts/shortcut.hpp"
#include "backend/shortcuts/shortcuts.hpp"

using namespace std;
using namespace Shortcuts;

namespace {

int failures{};

void check(bool is_true, string_view what, source_location at = source_location::current()) {
	if(is_true)
		return;
	++failures;
	println(stderr, "{}:{}: {}", at.file_name(), at.line(), what);
}

#define CHECK(...) check((__VA_ARGS__), #__VA_ARGS__)

constexpr uint8_t k_super{64};
constexpr uint8_t k_super_shift{65};

string text_of(string_view keys) {
	const auto chord{parse_chord(keys)};
	return chord ? to_string(*chord) : string{"error"};
}

void test_parsing() {
	CHECK(parse_chord("SUPER + SHIFT + T") == Chord{.mods = k_super_shift, .key = "T"});
	CHECK(text_of("shift+super+t") == "SUPER + SHIFT + T");
	CHECK(text_of("  Alt +control +  Return ") == "CTRL + ALT + Return");
	CHECK(text_of("MOD4 + WIN + space") == "SUPER + space");
	CHECK(text_of("super + return") == "SUPER + Return");
	CHECK(text_of("SUPER + F5") == "SUPER + F5");
	CHECK(text_of("SUPER + xf86audiomute") == "SUPER + XF86AudioMute");
	CHECK(text_of("SUPER + 1") == "SUPER + 1");
	CHECK(text_of("SUPER + comma") == "SUPER + comma");

	const auto error_of{[](string_view keys) { return parse_chord(keys).error_or(ChordError{255}); }};
	CHECK(error_of("") == ChordError::Empty);
	CHECK(error_of("   ") == ChordError::Empty);
	CHECK(error_of("T") == ChordError::NeedsModifier);
	CHECK(error_of("SHIFT + T") == ChordError::NeedsModifier);
	CHECK(error_of("SUPER +") == ChordError::UnknownKey);
	CHECK(error_of("SUPER + SHIFT") == ChordError::UnknownKey);
	CHECK(error_of("HYPER + T") == ChordError::UnknownModifier);
	CHECK(error_of("+ T") == ChordError::UnknownModifier);
	CHECK(error_of("SUPER + NoSuchKey") == ChordError::UnknownKey);
	CHECK(error_of(string(65, 'A')) == ChordError::TooLong);
}

void test_hostile_input() {
	for(const string_view keys : {
			"SUPER + T\", hl.dsp.exec_cmd(\"rm\")) --",
			"SUPER + T\n",
			"SUPER + T;exec",
			"SUPER + T,exec,rm",
			"SUPER + $(id)",
			"SUPER + code:28",
			"SUPER + mouse:272",
			"SUPER + ]]",
			"SUPER + \xc3\xa9",
			"SUPER\n + T",
		})
		CHECK(!parse_chord(keys));
	CHECK(!parse_chord(string_view{"SUPER + T\0x", 11}));
	CHECK(!find_action("rm"));
	CHECK(!find_action("timer; rm"));
	CHECK(!find_action(""));
	CHECK(find_action("wifi") == Action::Wifi);
	for(size_t i{}; i < k_commands.size(); ++i)
		CHECK(find_action(k_commands[i]) == static_cast<Action>(i));

	vector<Config::Shortcut> many(1000, {.keys = "SUPER + A", .action = "timer"});
	many[40] = {.keys = "SUPER + B", .action = "timer"};
	CHECK(read_entries(many).size() == 1); // 40 is past the limit
}

void test_entries() {
	const vector<Config::Shortcut> config{
		{.keys = "SUPER + T", .action = "timer"},
		{.keys = "super+t", .action = "music"}, // the same keys again
		{.keys = "SUPER + M", .action = "nonsense"},
		{.keys = "", .action = "music"},
		{.keys = "SUPER + G", .action = "glance", .replace = true},
	};
	const auto entries{read_entries(config)};
	CHECK(entries == vector<Entry>{
		{.chord = {k_super, "T"}, .action = Action::Timer},
		{.chord = {k_super, "G"}, .action = Action::Glance, .can_replace = true},
	});
	CHECK(read_entries(Config::get_suggested_shortcuts()).size() == 5);
}

void test_quoting() {
	CHECK(quote_lua("SUPER + T") == R"("SUPER + T")");
	CHECK(quote_lua("a\"b\\c\n]]") == R"("a\034b\092c\010\093\093")");
	CHECK(quote_lua("\xc3\xa9") == R"("\195\169")");
	CHECK(quote_shell("/a b/c") == "'/a b/c'");
	CHECK(quote_shell("/it's") == R"('/it'\''s')");

	const Entry entry{.chord = {k_super_shift, "T"}, .action = Action::Timer};
	CHECK(make_lua_bind(entry, "/opt/a\"b/angland") ==
		R"(eval rawset(_G, "angland SUPER + SHIFT + T", hl.bind("SUPER + SHIFT + T", )"
		R"(hl.dsp.exec_cmd("'/opt/a\034b/angland' timer"), { description = "Angland Settings: timer" })))");
	CHECK(make_lua_unbind(entry.chord) == R"(eval hl.unbind("SUPER + SHIFT + T"))");
	CHECK(make_keyword_bind(entry, "/usr/bin/angland") ==
		"keyword bindd SUPER SHIFT,T,Angland Settings: timer,exec,/usr/bin/angland timer");
	CHECK(!make_keyword_bind(entry, "/opt/a,b/angland"));
	CHECK(!make_keyword_bind(entry, "/opt/$HOME/angland"));
	CHECK(!make_keyword_bind(entry, "/opt/a#b/angland"));
	CHECK(make_keyword_unbind(entry.chord) == "keyword unbind SUPER SHIFT,T");
}

void test_bind_list() {
	const auto binds{parse_binds(R"([{"locked": false, "mouse": false, "modmask": 65, "submap": "", "key": "G",
		"keycode": 0, "catch_all": false, "description": "Angland Settings: glance", "dispatcher": "__lua", "arg": "7"}])")};
	CHECK(binds && binds->size() == 1);
	if(binds && binds->size() == 1) {
		CHECK(get_action(binds->front()) == Action::Glance);
		CHECK(is_on(binds->front(), {k_super_shift, "g"}));
		CHECK(!is_on(binds->front(), {k_super, "G"}));
	}
	CHECK(parse_binds("[]") && parse_binds("[]")->empty());
	CHECK(!parse_binds(""));
	CHECK(!parse_binds("unknown request"));
	CHECK(!parse_binds(R"([{"key": "G")"));
	CHECK(!get_action({.description = "Angland"}));
	CHECK(!get_action({.description = "Angland Settings: rm"}));
	CHECK(!get_action({.description = "x Angland Settings: timer"}));
}

void test_plan() {
	const Entry timer{.chord = {k_super, "T"}, .action = Action::Timer};
	const Entry music{.chord = {k_super, "M"}, .action = Action::Music};
	const Bind  our_timer{.modmask = 64, .key = "t", .description = get_description(Action::Timer)};
	const Bind  foreign{.modmask = 64, .key = "T", .description = "Terminal"};
	const Bind  in_submap{.modmask = 64, .submap = "resize", .key = "T"};
	Entry       taking{timer};
	taking.can_replace = true;

	const auto plan{[](vector<Entry> wanted, vector<Entry> known, vector<Bind> binds) { return make_plan(wanted, known, binds); }};

	auto p{plan({timer, music}, {}, {})};
	CHECK(p.add.size() == 2 && p.remove.empty() && p.conflicts.empty());

	p = plan({timer}, {timer}, {our_timer}); // nothing to do
	CHECK(p.add.empty() && p.remove.empty() && p.remove_own.empty() && p.conflicts.empty());

	p = plan({timer}, {}, {our_timer}); // left by a crash, perhaps of another build
	CHECK(p.remove == vector{timer.chord} && p.add == vector{timer});

	p = plan({}, {timer}, {our_timer});
	CHECK(p.remove == vector{timer.chord} && p.add.empty());

	p = plan({timer}, {timer}, {our_timer, our_timer}); // twice would open and close the page
	CHECK(p.remove == vector{timer.chord} && p.add == vector{timer});

	p = plan({timer}, {}, {foreign});
	CHECK(p.conflicts == vector{timer} && p.add.empty() && p.remove.empty());

	p = plan({taking}, {}, {foreign});
	CHECK(p.remove == vector{timer.chord} && p.add == vector{taking} && p.conflicts.empty());

	p = plan({timer}, {timer}, {our_timer, foreign}); // someone joined our keys: only ours may go
	CHECK(p.remove.empty() && p.remove_own.size() == 1 && p.conflicts == vector{timer} && p.add.empty());

	p = plan({timer}, {}, {in_submap}); // no conflict: they never fire together
	CHECK(p.add == vector{timer} && p.remove.empty() && p.conflicts.empty());

	p = plan({}, {timer}, {our_timer, in_submap});
	CHECK(p.remove.empty() && p.remove_own.size() == 1);

	p = plan({taking}, {}, {foreign, in_submap}); // unbinding would cost the submap its bind
	CHECK(p.conflicts == vector{taking} && p.remove.empty());

	p = plan({}, {}, {foreign, in_submap, {.modmask = 64, .key = "A", .description = "Angland Settings: rm"}});
	CHECK(p.remove.empty() && p.remove_own.empty());
}

// Stands in for Hyprland's request socket. It knows only the requests the island sends.
class FakeHyprland {
public:
	explicit FakeHyprland(const filesystem::path& dir) {
		sockaddr_un address{.sun_family = AF_UNIX, .sun_path = {}};
		ranges::copy((dir / ".socket.sock").string(), address.sun_path);
		fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
		if(bind(fd_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == -1 || listen(fd_, 16) == -1)
			abort();
		thread_ = jthread{[this] { serve(); }};
	}

	~FakeHyprland() {
		::shutdown(fd_, SHUT_RDWR);
		thread_.join();
		close(fd_);
	}

	void add(Bind bind) {
		const lock_guard lock{mutex_};
		binds_.push_back(std::move(bind));
	}

	void reload() {
		const lock_guard lock{mutex_};
		erase_if(binds_, [](const Bind& b) { return get_action(b).has_value(); });
	}

	vector<Bind> get_binds() {
		const lock_guard lock{mutex_};
		return binds_;
	}

	vector<string> take_requests() {
		const lock_guard lock{mutex_};
		return exchange(requests_, {});
	}

	atomic<bool> has_lua_{true};
	atomic<bool> is_hung_{};

private:
	void serve() {
		for(int client; (client = accept(fd_, nullptr, nullptr)) != -1; close(client)) {
			array<char, 4096> buffer{};
			const ssize_t     n{read(client, buffer.data(), buffer.size())};
			if(n <= 0)
				continue;
			if(is_hung_) {
				this_thread::sleep_for(chrono::milliseconds{400});
				continue;
			}
			const string reply{answer({buffer.data(), static_cast<size_t>(n)})};
			static_cast<void>(::send(client, reply.data(), reply.size(), MSG_NOSIGNAL));
		}
	}

	static string between(string_view text, string_view from, string_view to) {
		const auto begin{text.find(from)};
		if(begin == string_view::npos)
			return {};
		const auto rest{text.substr(begin + from.size())};
		return string{rest.substr(0, rest.find(to))};
	}

	string answer(string_view request) {
		const lock_guard lock{mutex_};
		if(request == "j/binds") {
			string json{"["};
			for(const Bind& b : binds_)
				json += format(R"({}{{"locked": false, "modmask": {}, "submap": "{}", "key": "{}", "keycode": 0, "description": "{}"}})",
					json.size() > 1 ? "," : "", b.modmask, b.submap, b.key, b.description);
			return json + "]";
		}
		requests_.emplace_back(request);
		const auto unbind{[&](const Chord& chord) { erase_if(binds_, [&](const Bind& b) { return is_on(b, chord); }); }};
		if(request.starts_with("eval ")) {
			if(!has_lua_)
				return "eval is only supported with the lua config manager";
			if(const auto keys{between(request, "hl.unbind(\"", "\"")}; !keys.empty()) {
				unbind(*parse_chord(keys));
			} else if(request.contains(":unbind()")) {
				const auto chord{*parse_chord(between(request, "\"angland ", "\""))};
				erase_if(binds_, [&](const Bind& b) { return is_on(b, chord) && get_action(b); });
			} else {
				const auto chord{*parse_chord(between(request, "hl.bind(\"", "\""))};
				binds_.push_back({.modmask = chord.mods, .key = chord.key, .description = between(request, "description = \"", "\"")});
			}
			return "ok";
		}
		if(has_lua_)
			return "keyword can't work with non-legacy parsers. Use eval.";
		const auto keys{[](string text) {
			ranges::replace(text, ' ', '+');
			ranges::replace(text, ',', '+');
			return *parse_chord(text);
		}};
		if(request.starts_with("keyword unbind ")) {
			unbind(keys(string{request.substr(15)}));
		} else {
			const string arguments{request.substr(string_view{"keyword bindd "}.size())};
			const auto   end{arguments.find(',', arguments.find(',') + 1)};
			const auto   chord{keys(arguments.substr(0, end))};
			binds_.push_back({.modmask = chord.mods, .key = chord.key, .description = between(arguments.substr(end), ",", ",")});
		}
		return "ok";
	}

	int            fd_{-1};
	mutex          mutex_{};
	vector<Bind>   binds_{};
	vector<string> requests_{};
	jthread        thread_{};
};

int count_ours(const vector<Bind>& binds) {
	return static_cast<int>(ranges::count_if(binds, [](const Bind& b) { return get_action(b).has_value(); }));
}

void test_session(const filesystem::path& dir) {
	for(const bool has_lua : {true, false}) {
		FakeHyprland hyprland{dir};
		hyprland.has_lua_ = has_lua;
		hyprland.add({.modmask = 65, .key = "M", .description = "Mail"});
		hyprland.add({.modmask = 64, .key = "Q", .description = "Angland Settings: wifi"}); // left by a crash

		auto shortcuts{Config::get_suggested_shortcuts()};
		Shortcuts::start(shortcuts);
		auto binds{hyprland.get_binds()};
		CHECK(count_ours(binds) == 4 && binds.size() == 5); // all but music, and the person's own
		CHECK(find_usage(binds, {k_super_shift, "M"}).rival);
		CHECK(!ranges::any_of(binds, [](const Bind& b) { return b.key == "Q"; }));

		hyprland.take_requests();
		Shortcuts::apply(shortcuts); // the same entries: not one request
		CHECK(hyprland.take_requests().empty());

		shortcuts[0].keys   = "SUPER + ALT + T";
		shortcuts[1].replace = true;
		Shortcuts::apply(shortcuts);
		binds = hyprland.get_binds();
		CHECK(hyprland.take_requests().size() == 4); // timer moved, mail replaced; the others stay
		CHECK(count_ours(binds) == 5 && binds.size() == 5);

		hyprland.reload();
		hyprland.add({.modmask = 65, .key = "C", .description = "Calculator"});
		Shortcuts::refresh();
		binds = hyprland.get_binds();
		CHECK(count_ours(binds) == 4 && binds.size() == 5);

		Shortcuts::stop();
		binds = hyprland.get_binds();
		CHECK(count_ours(binds) == 0 && binds.size() == 1 && binds.front().description == "Calculator");
		filesystem::remove(dir / ".socket.sock");
	}
}

void test_speed(const filesystem::path& dir) {
	using Clock = chrono::steady_clock;
	const auto ms{[](Clock::duration d) { return chrono::duration<double, milli>{d}.count(); }};
	FakeHyprland hyprland{dir};
	for(int i{}; i < 150; ++i)
		hyprland.add({.modmask = 64, .key = format("F{}", i), .description = "Something the person has bound"});
	const auto shortcuts{Config::get_suggested_shortcuts()};
	auto       began{Clock::now()};
	Shortcuts::start(shortcuts);
	println("5 binds next to 150 others: {:.2f} ms", ms(Clock::now() - began));
	CHECK(count_ours(hyprland.get_binds()) == 5);

	hyprland.is_hung_ = true;
	began             = Clock::now();
	Shortcuts::refresh();
	const double waited{ms(Clock::now() - began)};
	println("a compositor that does not answer: {:.0f} ms", waited);
	CHECK(waited < 300);
	hyprland.is_hung_ = false;
	Shortcuts::stop();
}

}

int main() {
	test_parsing();
	test_hostile_input();
	test_entries();
	test_quoting();
	test_bind_list();
	test_plan();

	string dir{(filesystem::temp_directory_path() / "angland-test-XXXXXX").string()};
	if(!mkdtemp(dir.data()))
		return 1;
	const auto sockets{filesystem::path{dir} / "hypr" / "test"};
	filesystem::create_directories(sockets);
	// Never the real session: everything below looks only at these.
	setenv("XDG_RUNTIME_DIR", dir.c_str(), 1);
	setenv("HYPRLAND_INSTANCE_SIGNATURE", "test", 1);
	unsetenv("WAYLAND_DISPLAY");
	test_session(sockets);
	test_speed(sockets);
	filesystem::remove_all(dir);
	return failures == 0 ? 0 : 1;
}
