#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <print>
#include <source_location>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "backend/calendar/accounts.hpp"
#include "backend/calendar/feed.hpp"
#include "backend/calendar/status.hpp"
#include "lyricsmpris/detail/http.hpp"

using namespace std;
using namespace std::chrono;

namespace {

int failures{};

void check(bool is_true, string_view what, source_location at = source_location::current()) {
	if(is_true)
		return;
	++failures;
	println(stderr, "{}:{}: {}", at.file_name(), at.line(), what);
}

#define CHECK(...) check((__VA_ARGS__), #__VA_ARGS__)

string link_of(string_view text) {
	const auto link{Accounts::normalize_link(text)};
	if(link)
		return *link;
	constexpr array k_errors{"empty", "not secure", "not a link"};
	return k_errors[static_cast<size_t>(link.error())];
}

void test_links() {
	CHECK(
		link_of("https://calendar.example/ical/secret/basic.ics") == "https://calendar.example/ical/secret/basic.ics");
	CHECK(link_of("  webcal://p01.example/published/2/abc\n") == "https://p01.example/published/2/abc");
	CHECK(link_of("WEBCAL://P01.example/x") == "https://P01.example/x");
	CHECK(link_of("https://me:pass%20word@cloud.example:8443/c?export") ==
		"https://me:pass%20word@cloud.example:8443/c?export");
	CHECK(link_of("") == "empty");
	CHECK(link_of(" \n") == "empty");
	CHECK(link_of("http://calendar.example/a.ics") == "not secure");
	CHECK(link_of("http://localhost:1/a.ics") == "not secure");
	for(const string_view bad : {"file:///etc/passwd",
			"ftp://x/y",
			"calendar.example/a.ics",
			"https://",
			"webcal://",
			"https:///x",
			"https://a b/c",
			"https://a/b\nhttps://c/d",
			"javascript:alert(1)",
			"https://h\"/",
			"gopher://x",
			"https://me:pass@/x"})
		check(link_of(bad) == "not a link", bad);
	check(link_of("https://a/" + string(3000, 'x')) == "not a link", "a link of 3000 bytes");
}

string read_file(const filesystem::path& path) {
	ifstream file{path};
	return {istreambuf_iterator<char>{file}, istreambuf_iterator<char>{}};
}

unsigned get_mode(const filesystem::path& path) {
	struct stat info{};
	return stat(path.c_str(), &info) == 0 ? info.st_mode & 07777 : 0;
}

void test_file() {
	array<char, 32>        folder{"/tmp/angland-calendar-XXXXXX"};
	const filesystem::path home{mkdtemp(folder.data())};
	setenv("HOME", home.c_str(), 1);
	const auto path{Accounts::get_path()};
	CHECK(path == home / ".config/angland/calendars.json");
	CHECK(Accounts::load() && Accounts::load()->empty());

	const vector<Accounts::Account> two{
		{.id_ = Accounts::make_id(), .name_ = "Work \"A\" ü", .link_ = "https://a.example/s", .color_ = "#FF9F0A"},
		{.id_            = Accounts::make_id(),
			.name_       = "Home",
			.link_       = "https://b.example/s",
			.color_      = "#30D158",
			.is_enabled_ = false},
	};
	CHECK(two[0].id_.size() == 16 && two[0].id_ != two[1].id_);
	umask(0);
	CHECK(Accounts::save(two).has_value());
	CHECK(get_mode(path) == 0600);
	CHECK(Accounts::load() == two);
	CHECK(distance(filesystem::directory_iterator{path.parent_path()}, {}) == 1); // no temporary file left

	// Keys of a newer version, and a file that everyone can read.
	ofstream{path}
		<< R"({"future": {"a": [1, 2]}, "calendars": [{"link": "https://a.example/s", "name": "A", "sync": "slow", "color": "red"}]})";
	chmod(path.c_str(), 0644);
	auto one{Accounts::load()};
	CHECK(one && one->size() == 1 && one->front().color_ == "#0A84FF" && one->front().id_ == "n0" &&
		one->front().is_enabled_);
	CHECK(get_mode(path) == 0600);
	one->front().name_ = "B";
	CHECK(Accounts::save(*one).has_value());
	const string text{read_file(path)};
	CHECK(text.contains("\"future\"") && text.contains("\"sync\":\"slow\"") && text.contains("\"B\""));
	CHECK(Accounts::load() == *one);

	// A broken file is left alone.
	for(const string_view broken : {"{",
			"[]",
			R"({"calendars": 5})",
			R"({"calendars": [{"name": "no link"}]})",
			R"({"calendars": [{"link": 5}]})"}) {
		ofstream{path} << broken;
		const auto result{Accounts::load()};
		check(!result && result.error() == Accounts::FileError::Broken, broken);
	}
	ofstream{path} << "{";
	CHECK(!Accounts::save(two) && read_file(path) == "{");

	// A link to somewhere else, a folder, a file that is too large.
	filesystem::remove(path);
	filesystem::create_symlink(home / "elsewhere.json", path);
	ofstream{home / "elsewhere.json"} << "{}";
	CHECK(Accounts::load().error() == Accounts::FileError::Link);
	CHECK(Accounts::save(two).error() == Accounts::FileError::Link);
	CHECK(filesystem::is_symlink(path) && read_file(home / "elsewhere.json") == "{}");
	filesystem::remove(path);
	filesystem::create_directory(path);
	CHECK(!Accounts::load() && !Accounts::save(two));
	filesystem::remove(path);
	ofstream{path} << string(3'000'000, ' ');
	CHECK(!Accounts::load());
	filesystem::remove_all(home);
}

#ifndef NDEBUG

// A web server of a few lines, for what a calendar server may answer.
class Server {
public:
	Server() :
		fd_{socket(AF_INET, SOCK_STREAM, 0)} {
		sockaddr_in address{.sin_family = AF_INET, .sin_port = 0, .sin_addr = {htonl(INADDR_LOOPBACK)}, .sin_zero = {}};
		socklen_t   size{sizeof(address)};
		if(bind(fd_, reinterpret_cast<const sockaddr*>(&address), size) != 0 || listen(fd_, 8) != 0)
			exit(1);
		getsockname(fd_, reinterpret_cast<sockaddr*>(&address), &size);
		port_   = ntohs(address.sin_port);
		thread_ = jthread{[this](const stop_token& stop) { run(stop); }};
	}

	~Server() {
		thread_.request_stop();
		thread_.join();
		close(fd_);
	}

	[[nodiscard]] string link(string_view path) const { return format("http://127.0.0.1:{}{}", port_, path); }

	atomic<int> seen_{};

private:
	int      fd_{};
	uint16_t port_{};
	jthread  thread_{};

	void run(const stop_token& stop) {
		while(!stop.stop_requested()) {
			pollfd wait{.fd = fd_, .events = POLLIN, .revents = 0};
			if(poll(&wait, 1, 50) != 1)
				continue;
			const int client{accept(fd_, nullptr, nullptr)};
			answer(client, stop);
			close(client);
		}
	}

	void answer(int client, const stop_token& stop) {
		string            request{};
		array<char, 4096> buffer{};
		while(!request.contains("\r\n\r\n"))
			if(const ssize_t n{recv(client, buffer.data(), buffer.size(), 0)}; n > 0)
				request.append(buffer.data(), static_cast<size_t>(n));
			else
				return;
		++seen_;
		const string          path{request.substr(4, request.find(' ', 4) - 4)};
		const auto            reply{[&](string_view status, string_view headers, string_view body) {
			const string text{format("HTTP/1.1 {}\r\nConnection: close\r\nContent-Length: {}\r\n{}\r\n{}",
				status,
				body.size(),
				headers,
				body)};
			for(string_view rest{text}; !rest.empty();) {
				const ssize_t n{send(client, rest.data(), rest.size(), MSG_NOSIGNAL)};
				if(n <= 0)
					return;
				rest.remove_prefix(static_cast<size_t>(n));
			}
		}};
		constexpr string_view k_calendar{"BEGIN:VCALENDAR\r\nX-WR-CALNAME:Invented\r\nBEGIN:VEVENT\r\nDTSTART:"
										 "20260101T100000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n"};
		if(path == "/good")
			request.contains("If-None-Match: \"v1\"") && request.contains("If-Modified-Since: yesterday")
				? reply("304 Not Modified", "ETag: \"v1\"\r\n", "")
				: reply("200 OK", "ETag: \"v1\"\r\nLast-Modified: yesterday\r\n", k_calendar);
		else if(path == "/moved")
			reply("302 Found", "Location: /good\r\n", "");
		else if(path == "/circle")
			reply("302 Found", "Location: /circle\r\n", "");
		else if(path == "/file")
			reply("302 Found", "Location: file:///etc/passwd\r\n", "");
		else if(path == "/page")
			reply("200 OK", "Content-Type: text/html\r\n", "<html>Sign in</html>");
		else if(path == "/denied")
			reply("403 Forbidden", "", "");
		else if(path == "/broken")
			reply("500 Oops", "", "");
		else if(path == "/huge")
			reply("200 OK", "", string(Feed::k_max_bytes + 10, 'x'));
		else if(path == "/silent")
			while(!stop.stop_requested())
				this_thread::sleep_for(20ms);
		else
			reply("404 Not Found", "", "");
	}
};

void test_download() {
	Server     server{};
	const auto result_of{[&](string_view path) {
		const auto calendar{Feed::load(server.link(path), {})};
		return calendar ? Feed::Result::Ok : calendar.error();
	}};
	CHECK(Accounts::normalize_link(server.link("/good")).error() == Accounts::LinkError::NotSecure);
	setenv("ANGLAND_TEST_HTTP", "1", 1);
	CHECK(Accounts::normalize_link(server.link("/good")).has_value());

	using enum Feed::Result;
	const auto good{Feed::load(server.link("/good"), {})};
	CHECK(good && good->name_ == "Invented" && good->events_.size() == 1);
	CHECK(result_of("/moved") == Ok);
	CHECK(result_of("/none") == NotFound);
	CHECK(result_of("/denied") == Denied);
	CHECK(result_of("/broken") == Failed);
	CHECK(result_of("/page") == NotCalendar);
	CHECK(result_of("/huge") == TooLarge);
	CHECK(result_of("/circle") == Failed);
	CHECK(result_of("/file") == NotSecure);
	CHECK(server.seen_ < 20);
	const auto none{Feed::load("http://127.0.0.1:1/x", {})};
	CHECK(!none && none.error() == Offline);
	const auto file{Feed::load("file:///etc/passwd", {})};
	CHECK(!file && file.error() == NotSecure);

	// What the island does: ask whether anything changed.
	const auto client{Feed::make_client()};
	const auto ask{[&](LyricsMpris::Detail::HttpRequest request) {
		CHECK(client->enqueue(std::move(request)));
		while(true) {
			vector<pollfd> fds{from_range, client->get_poll_fds()};
			poll(fds.data(), fds.size(), 10);
			if(auto responses{client->process(fds, steady_clock::now())}; responses && !responses->empty())
				return std::move(responses->front());
		}
	}};
	const auto first{ask(Feed::make_request(1, server.link("/good")))};
	CHECK(first.etag_ == "\"v1\"" && first.last_modified_ == "yesterday" && Feed::judge(first) == Ok);
	auto again{Feed::make_request(2, server.link("/good"))};
	again.etag_          = first.etag_;
	again.last_modified_ = first.last_modified_;
	const auto second{ask(std::move(again))};
	CHECK(second.id_ == 2 && Feed::judge(second) == Unchanged && second.body_.empty());

	// Closing the window ends a load that hangs.
	stop_source   stop{};
	const auto    begin{steady_clock::now()};
	const jthread stopper{[&] {
		this_thread::sleep_for(100ms);
		stop.request_stop();
	}};
	CHECK(!Feed::load(server.link("/silent"), stop.get_token()));
	CHECK(steady_clock::now() - begin < 1s);

	// An https link never leads to an unencrypted one: needs a certificate, see the report of branch `calendar`.
}

#endif

void test_status() {
	CHECK(Status::format_age(-5s) == "just now"); // the clock was set back
	CHECK(Status::format_age(59s) == "just now");
	CHECK(Status::format_age(60s) == "1 min ago");
	CHECK(Status::format_age(59min) == "59 min ago");
	CHECK(Status::format_age(1h) == "1 hour ago");
	CHECK(Status::format_age(23h + 59min) == "23 hours ago");
	CHECK(Status::format_age(days{1}) == "1 day ago");
	CHECK(Status::format_age(days{40}) == "40 days ago");

	const filesystem::path folder{filesystem::temp_directory_path() / format("angland-status-{}", getpid())};
	filesystem::create_directories(folder);
	setenv("XDG_RUNTIME_DIR", folder.c_str(), 1);
	setenv("WAYLAND_DISPLAY", "wayland-7", 1);
	CHECK(Status::get_path() == (folder / "angland-wayland-7-calendars.json").string());
	CHECK(Status::load().empty());
	const auto  now{floor<seconds>(system_clock::now())};
	const array entries{Status::Entry{.id_ = "a", .result_ = Feed::Result::Ok, .updated_ = now, .is_loading_ = false},
		Status::Entry{.id_ = "b", .result_ = Feed::Result::NotFound, .updated_ = {}, .is_loading_ = true}};
	Status::save(entries);
	struct stat info{};
	CHECK(stat(Status::get_path().c_str(), &info) == 0 && (info.st_mode & 0777) == 0600);
	const auto read{Status::load()};
	CHECK(read.size() == 2);
	if(read.size() == 2) {
		CHECK(read[0].id_ == "a" && read[0].result_ == Feed::Result::Ok && read[0].updated_ == now &&
			!read[0].is_loading_);
		CHECK(read[1].id_ == "b" && read[1].result_ == Feed::Result::NotFound && !read[1].updated_ &&
			read[1].is_loading_);
	}
	ofstream{Status::get_path()} << "[{\"id\": 5";
	CHECK(Status::load().empty());
	Status::remove();
	CHECK(!filesystem::exists(Status::get_path()));
	filesystem::remove_all(folder);
}

}

int main() {
	for(size_t i{}; i < 9; ++i)
		CHECK(Feed::from_string(Feed::to_string(static_cast<Feed::Result>(i))) == static_cast<Feed::Result>(i));
	CHECK(Feed::from_string("something") == Feed::Result::Failed);
	test_links();
	test_file();
	test_status();
#ifdef NDEBUG
	// Release builds have no way to load without encryption, so there is nothing to talk to.
	setenv("ANGLAND_TEST_HTTP", "1", 1);
	CHECK(link_of("http://127.0.0.1:80/a.ics") == "not secure");
	println("downloads are tested in debug builds only");
#else
	test_download();
#endif
	if(failures == 0)
		println("ok");
	return failures == 0 ? 0 : 1;
}
