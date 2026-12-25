#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include <poll.h>
#include <unistd.h>

#include "backend/plugins/runner.hpp"

using namespace std;
using namespace std::chrono;
using namespace Plugin;
namespace fs = std::filesystem;

static int failures{};

#define CHECK(x)                                   \
	do {                                           \
		if(!(x)) {                                 \
			printf("line %d: %s\n", __LINE__, #x); \
			++failures;                            \
		}                                          \
	} while(false)

/// @brief Waits as the main loop does; returns how often it woke up.
template<typename Done>
int run(Runner& r, milliseconds most, Done done) {
	const auto end{Runner::Clock::now() + most};
	int        wakes{};
	while(Runner::Clock::now() < end && !done()) {
		vector<pollfd> fds{};
		r.append_poll_fds(fds);
		auto wait{ceil<milliseconds>(end - Runner::Clock::now())};
		if(const auto deadline{r.get_deadline()})
			wait = min(wait, max(ceil<milliseconds>(*deadline - Runner::Clock::now()), 0ms));
		poll(fds.data(), fds.size(), static_cast<int>(wait.count()));
		r.process(Runner::Clock::now(), true);
		++wakes;
	}
	return wakes;
}

Manifest shell(const string& code, int every) {
	return {.id_ = "test", .run_ = {"sh", "-c", code}, .every_ = every, .folder_ = fs::temp_directory_path()};
}

void test_lines() {
	CHECK((parse_line("42 °C") == Reading{.text_ = "42 °C", .is_shown_ = true}));
	CHECK((parse_line("  a\tb\x01 c \r") == Reading{.text_ = "a b c", .is_shown_ = true}));
	CHECK(!parse_line("").is_shown_ && !parse_line("   ").is_shown_);
	CHECK((parse_line(R"({"text":"hot","level":"error","more":1})") == Reading{.text_ = "hot", .level_ = Level::Error, .is_shown_ = true}));
	CHECK(parse_line(R"({"text":""})").is_shown_ && !parse_line(R"({"text":"x","hide":true})").is_shown_);
	CHECK(parse_line(R"({"text":)").text_ == R"({"text":)");
	CHECK(parse_line(string(5000, 'x')).text_.size() == k_max_text);
	CHECK(parse_line("ok\xff\xfe").text_ == "ok" && parse_line("\xe2\x82").text_.empty());
}

void test_manifests() {
	const fs::path root{fs::temp_directory_path() / ("angland-plugins-" + to_string(getpid()))};
	const auto     write = [&](const string& id, const string& json) {
        fs::create_directories(root / id);
        ofstream{root / id / "plugin.json"} << json;
	};
	write("good", R"({"name":"Good","icon":"../../x/icon.png","run":["./a.sh"],"every":-5,"later":true})");
	write("glyph", R"({"icon":"pulse","click":["true"],"every":9999999})");
	write("empty", R"({"name":"Nothing to run"})");
	write("broken", R"({"name":)");
	write("Bad Name", R"({"run":["true"]})");
	ofstream{root / "good/icon.png"} << "x";
	const auto good{read_manifest(root / "good")};
	CHECK(good && good->name_ == "Good" && good->every_ == 0 && good->icon_ == (root / "good/icon.png").string());
	const auto glyph{read_manifest(root / "glyph")};
	CHECK(glyph && glyph->name_ == "glyph" && glyph->icon_ == "pulse" && glyph->every_ == k_max_every);
	for(const char* id : {"empty", "broken", "Bad Name", "missing"})
		CHECK(!read_manifest(root / id));
	const auto all{find_all(root)};
	CHECK(all.size() >= 2);
	fs::remove_all(root);
}

void test_runs() {
	{
		Runner r{shell("echo first; echo second; pwd > /dev/null", 3600)};
		run(r, 2s, [&] { return r.get_reading().is_shown_ && r.get_deadline() > Runner::Clock::now() + 1min; });
		CHECK(r.get_reading().text_ == "second");
		CHECK(run(r, 300ms, [] { return false; }) <= 1); // it sleeps until the next run
	}
	{
		Runner r{shell("echo no newline | tr -d '\\n'", 3600)};
		run(r, 2s, [&] { return r.get_reading().is_shown_; });
		CHECK(r.get_reading().text_ == "no newline");
	}
	{ // keeps running and speaks when it likes
		Runner r{shell("echo a; sleep .5; echo b; sleep 60", 0)};
		run(r, 1s, [&] { return r.get_reading().text_ == "a"; });
		CHECK(r.get_reading().text_ == "a");
		run(r, 2s, [&] { return r.get_reading().text_ == "b"; });
		CHECK(r.get_reading().text_ == "b");
	}
	{ // hangs, and has a child that would hold the pipe
		Runner     r{shell("sleep 61 & sleep 61", 3600), 400ms};
		const auto begin{Runner::Clock::now()};
		run(r, 3s, [&] { return r.get_deadline() > Runner::Clock::now() + 1min; });
		CHECK(Runner::Clock::now() - begin < 1s);
		CHECK(!r.get_reading().is_shown_);
	}
	{ // crashes at once
		Runner r{shell("echo x; kill -SEGV $$", 0)};
		run(r, 2500ms, [] { return false; });
		CHECK(!r.get_reading().is_shown_ && !r.is_given_up());
		CHECK(r.get_deadline() > Runner::Clock::now() + 1s);
	}
	{
		Runner r{Manifest{.id_ = "none", .run_ = {"/no/such/program"}, .folder_ = "/tmp"}};
		CHECK(run(r, 500ms, [] { return false; }) <= 3);
		CHECK(!r.get_reading().is_shown_);
	}
	{ // never stops talking
		Runner    r{shell("yes flood", 0)};
		const int wakes{run(r, 1500ms, [] { return false; })};
		printf("flood: %d wakeups in 1.5 s\n", wakes);
		CHECK(r.get_reading().text_ == "flood" && wakes < 20);
	}
	{ // one endless line
		Runner r{shell("tr '\\0' x < /dev/zero", 0)};
		run(r, 800ms, [] { return false; });
		CHECK(!r.get_reading().is_shown_);
	}
	{ // only a button
		Runner r{Manifest{.id_ = "button", .click_ = {"true"}}};
		CHECK(r.get_reading().is_shown_ && !r.get_deadline());
	}
	const int fd{launch({"true"}, "/")};
	pollfd    p{.fd = fd, .events = POLLIN, .revents = 0};
	CHECK(fd != -1 && poll(&p, 1, 2000) == 1);
	clear_away(fd);
	CHECK(launch({"/no/such/program"}, "/") == -1);
	this_thread::sleep_for(50ms);
	CHECK(system("pgrep -P $PPID -x 'sleep|yes|tr' > /dev/null") != 0); // nothing of it is left
}

int main() {
	test_lines();
	test_manifests();
	test_runs();
	puts(failures == 0 ? "plugins: ok" : "plugins: failed");
	return failures == 0 ? 0 : 1;
}
