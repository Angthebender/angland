#include <chrono>
#include <cstdio>
#include <string>
#include <string_view>

#include "backend/notifications/message.hpp"

using namespace std;
using namespace std::chrono;
using namespace Notifications;

namespace {

int failures{};

void check(bool is_ok, string_view what) {
	if(is_ok)
		return;
	++failures;
	printf("FAILED: %.*s\n", static_cast<int>(what.size()), what.data());
}

Message make(uint32_t id, Urgency urgency = Urgency::Normal, string tag = {}) {
	Message message{};
	message.id_      = id;
	message.urgency_ = urgency;
	message.tag_     = std::move(tag);
	return message;
}

void test_text() {
	const auto plain = [](string_view text) { return to_plain_text(text, 100); };
	check(plain("<b>Bold</b> and <a href=\"x\">link</a>") == "Bold and link", "markup goes");
	check(plain("a < b, <3 and x > y") == "a < b, <3 and x > y", "other angle brackets stay");
	check(plain("one<br/>two\n\n three\t") == "one two three", "one paragraph");
	check(plain("R&amp;D &lt;b&gt; &#8364; &#x1F600; &nope; &") == "R&D <b> € 😀 &nope; &", "entities");
	check(plain("&#10;&#0;&#xD800;x\x01\x7f") == "x", "no control characters");
	check(to_plain_text("ééé", 3) == "é…", "cut between characters");
	check(to_plain_text(string(1'000'000, '<'), 50).size() < 60, "a huge text ends early");
}

void test_paths() {
	check(to_path("file:///home/a%20b/c%C3%A9.png") == "/home/a b/cé.png", "file address");
	check(to_path("firefox") == "firefox", "icon name");
	check(to_path("file:///a%0") == "/a%0" && to_path("file:///a%zz") == "/a%zz", "broken escapes stay");
	check(to_path("file:///a%00b") == "/a%00b", "no zero in a path");
}

void test_pictures() {
	Picture p{.width_ = 2, .height_ = 2, .stride_ = 8, .channels_ = 3, .data_ = vector<uint8_t>(14)};
	check(is_sound(p, 8), "the last row needs no padding");
	p.data_.pop_back();
	check(!is_sound(p, 8), "too little data");
	p = {.width_ = 2, .height_ = 2, .stride_ = 7, .channels_ = 4, .data_ = vector<uint8_t>(100)};
	check(!is_sound(p, 8), "rows overlap");
	p = {.width_ = -1, .height_ = 2, .stride_ = 8, .channels_ = 4, .data_ = {}};
	check(!is_sound(p, 8), "negative");
	p = {.width_ = 1 << 30, .height_ = 1 << 30, .stride_ = 1 << 30, .channels_ = 4, .data_ = {}};
	check(!is_sound(p, 8), "huge");
}

void test_apps() {
	check(is_same_app("firefox", "firefox", "Firefox"), "same");
	check(is_same_app("org.telegram.desktop", "org.telegram.desktop.desktop", "Telegram Desktop"), "with .desktop");
	check(is_same_app("discord", "", "Discord"), "by name");
	check(is_same_app("org.gnome.Nautilus", "", "nautilus"), "last part of the class");
	check(is_same_app("google-chrome", "", "Google Chrome"), "spaces and dashes");
	check(!is_same_app("kitty", "", "notify-send") && !is_same_app("", "", "") && !is_same_app("kitty", "", ""), "strangers");
}

void test_queue() {
	const auto now{Clock::now()};
	Queue      queue{};
	check(!queue.pop() && queue.is_empty(), "empty");
	queue.push(make(1), now);
	queue.push(make(2), now);
	queue.push(make(3, Urgency::Critical), now);
	check(!queue.push(make(1, Urgency::Low), now), "a new version of the same one");
	check(queue.pop()->id_ == 3, "critical first");
	check(queue.pop()->urgency_ == Urgency::Low, "the new version kept the place");
	check(queue.remove(2) && !queue.remove(2) && queue.is_empty(), "withdrawn");

	queue.push(make(4, Urgency::Normal, "volume"), now);
	check(queue.push(make(5, Urgency::Normal, "volume"), now) == 4u, "the same tag takes the place of the other");
	queue.push(make(6, Urgency::Critical), now);
	check(queue.drop_old(now + 10min) == vector<uint32_t>{5} && queue.pop()->id_ == 6, "old news go, critical ones stay");

	queue.push(make(100, Urgency::Critical), now);
	for(uint32_t i{}; i < 19; ++i)
		check(!queue.push(make(101 + i), now), "room for 20");
	check(queue.push(make(200), now) == 101u, "the oldest that is not critical makes room");
	check(queue.clear().size() == 20 && queue.is_empty(), "clear");
}

}

int main() {
	test_text();
	test_paths();
	test_pictures();
	test_apps();
	test_queue();
	if(failures == 0)
		puts("ok");
	return failures == 0 ? 0 : 1;
}
