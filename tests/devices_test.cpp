#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include <sys/socket.h>
#include <unistd.h>

#include "backend/devices/airpods.hpp"
#include "backend/devices/identify.hpp"
#include "backend/devices/queue.hpp"
#include "backend/devices/tracker.hpp"

using namespace std;
using namespace std::chrono;
using namespace Devices;

namespace {

int failures{};

void check(bool is_ok, const string& what) {
	if(is_ok)
		return;
	++failures;
	fprintf(stderr, "FAILED: %s\n", what.c_str());
}

const string k_resources{RESOURCES};

Traits make_usb(uint16_t vendor, uint16_t product, string name, optional<Kind> reported = {}) {
	return {.authority_ = Authority::Usb, .vendor_ = vendor, .product_ = product, .name_ = std::move(name), .reported_ = reported};
}

void test_mapping_file() {
	ifstream     file{k_resources + "/devices.txt"};
	const string text{istreambuf_iterator<char>{file}, {}};
	Rules        rules{};
	check(!text.empty(), "devices.txt is there");
	for(const size_t line : rules.add(text))
		check(false, format("devices.txt:{} makes sense", line));
	for(const string_view name : k_kind_names)
		check(filesystem::exists(format("{}/device-icons/{}.png", k_resources, name)), format("{} has an icon", name));

	const auto kind_of = [&](const Traits& t) { return identify(t, rules, {}).kind_; };
	const auto named   = [&](string name, optional<Kind> reported = {}) {
		return identify({.name_ = std::move(name), .reported_ = reported}, rules, {}).kind_;
	};
	Traits airpods{.name_ = "Somebody’s", .reported_ = Kind::Headphones};
	read_modalias("bluetooth:v004Cp200EdA100", airpods);
	check(airpods.authority_ == Authority::Bluetooth && airpods.vendor_ == 0x4c && airpods.product_ == 0x200e, "modalias");
	check(kind_of(airpods) == Kind::AirPodsPro, "numbers win over the reported type, whatever the name");
	Traits third{.name_ = "Somebody’s", .reported_ = Kind::Headphones};
	read_modalias("bluetooth:v004Cp2013dD415", third);
	check(kind_of(third) == Kind::AirPods3, "every generation has its own icon");
	read_modalias("bluetooth:v004Cp2027d242F", third);
	check(kind_of(third) == Kind::AirPodsPro3, "every generation of the Pro too");
	check(named("AirPods Pro 3") == Kind::AirPodsPro3 && named("My AirPods 4") == Kind::AirPods4, "by name as well");
	check(named("Magic Mouse", Kind::Mouse) == Kind::MagicMouse && named("Ang’s iPad", Kind::Phone) == Kind::IPad, "Apple's others");
	Traits pad{.name_ = "Wireless Controller", .reported_ = Kind::Gamepad};
	read_modalias("usb:v054Cp09CCd0100", pad);
	check(kind_of(pad) == Kind::PlayStation, "a controller over Bluetooth has USB numbers");
	check(identify(pad, rules, {}).name_ == "DualShock 4", "a better name than Wireless Controller");
	check(identify(pad, rules, {}).key_ == identify(make_usb(0x54c, 0x9cc, "Wireless Controller"), rules, {}).key_,
		"the same key on the cable");
	check(named("AirPods Max", Kind::Headphones) == Kind::AirPodsMax, "name picks the member of the family");
	check(named("AirPods Pro") == Kind::AirPodsPro, "airpods pro before airpods");
	check(named("Galaxy Buds2 (12AB)", Kind::Headset) == Kind::Earbuds, "earbuds report a headset");
	check(named("Pixel Buds Pro", Kind::Headphones) == Kind::Earbuds, "buds are no phone");
	check(named("Keyboard Mouse", Kind::Speaker) == Kind::Speaker, "a name cannot leave the reported family");
	check(named("XBOX Wireless Controller", Kind::Gamepad) == Kind::Xbox, "case does not matter");
	check(named("Something new") == Kind::Other, "fallback");
	check(identify({}, rules, {}).name_ == "Device", "a device without a name");
	check(kind_of(make_usb(0x1111, 0x2222, "Ultra Fit", Kind::Drive)) == Kind::Drive, "reported type");

	const map<string, Kind> chosen{{"usb:054c:09cc", Kind::Headset}};
	check(identify(pad, rules, chosen).kind_ == Kind::Headset, "the user's choice wins over all");

	Rules own{};
	check(own.add("usb 054C:09cc = gamepad, My pad # mine\n").empty(), "comments, upper case");
	own.add(text);
	check(identify(pad, own, {}).kind_ == Kind::Gamepad && identify(pad, own, {}).name_ == "My pad", "own file wins");
	check(Rules{}.add("usb 54c:9cc = gamepad\nusb 054c:09cc = banana\nhello\nname = mouse\n= \nusb = mouse\n") ==
			vector<size_t>{1, 2, 3, 4, 5, 6},
		"nonsense is told by its line");
}

void test_reading() {
	check(read_usb_interfaces(":030101:030000:030102:") == Kind::Keyboard, "keyboard with a mouse in it");
	check(read_usb_interfaces(":030102:030101:") == Kind::Mouse, "mouse with a keyboard in it");
	check(read_usb_interfaces(":080650:") == Kind::Drive, "drive");
	check(read_usb_interfaces(":ff5d01:") == Kind::Gamepad, "Xbox controller");
	check(!read_usb_interfaces(":010100:010200:030000:"), "sound says nothing yet");
	check(!read_usb_interfaces(""), "nothing");
	check(is_infrastructure(":090000:") && is_infrastructure(":e00101:"), "hub and radio");
	check(!is_infrastructure(":e00101:030101:") && !is_infrastructure(""), "a keyboard is no radio");
	for(const char* bad : {"", "usb:", "usb:v054C", "bluetooth:v00", "usb:vZZZZpZZZZ", "pci:v00001022d"}) {
		Traits t{};
		read_modalias(bad, t);
		check(t.authority_ == Authority::None, format("modalias {:?}", bad));
	}
	const string longest(500, 'x');
	check(identify({.name_ = longest}, {}, {}).name_.size() <= 60, "long names end");
	check(identify({.name_ = "a\nb\x01"}, {}, {}).name_ == "ab", "one line");
}

struct Bench {
	Tracker                    tracker_{};
	Tracker::Clock::time_point now_{Tracker::Clock::time_point{} + 1h};

	static Device make(string id, Bus bus, string key, string name = "x", string group = {}) {
		return {.id_ = std::move(id), .bus_ = bus, .key_ = std::move(key), .name_ = std::move(name), .kind_ = Kind::Other, .group_ = std::move(group), .battery_ = {}};
	}

	string pass(milliseconds time) {
		string      out{};
		const auto  end{now_ + time};
		while(true) {
			const auto next{tracker_.get_deadline()};
			now_ = next && *next <= end ? max(now_, *next) : end;
			for(const Alert& a : tracker_.take(now_))
				out += (a.is_connected_ ? "+" : "-") + a.device_.id_;
			if(!next || *next > end)
				return out;
		}
	}
};

void test_tracker() {
	const Device usb{Bench::make("usb", Bus::Usb, "usb:054c:09cc")};
	const Device radio{Bench::make("radio", Bus::Bluetooth, "usb:054c:09cc")};
	{
		Bench b{};
		b.tracker_.add(usb, b.now_, true);
		check(b.pass(10s).empty() && !b.tracker_.get_deadline(), "what was there is no news, and nothing ticks");
		b.tracker_.remove("usb", b.now_);
		check(b.pass(10s) == "-usb", "its end is");
		check(!b.tracker_.find("usb"), "gone");
	}
	{
		Bench b{};
		b.tracker_.add(usb, b.now_, false);
		check(b.pass(10s) == "+usb", "one alert");
		b.tracker_.remove("usb", b.now_);
		check(b.pass(300ms).empty(), "not at once");
		b.tracker_.add(usb, b.now_, false);
		check(b.pass(10s).empty(), "a loose cable");
		b.tracker_.remove("usb", b.now_);
		b.pass(300ms);
		b.tracker_.add(Bench::make("usb2", Bus::Usb, "usb:054c:09cc"), b.now_, false);
		check(b.pass(10s).empty() && b.tracker_.find("usb2"), "it comes back at another address");
		b.tracker_.remove("usb2", b.now_);
		b.pass(300ms);
		b.tracker_.add(Bench::make("usb2", Bus::Usb, "usb:1111:2222"), b.now_, false);
		check(b.pass(10s) == "+usb2", "another device in the same port");
	}
	{
		Bench b{};
		b.tracker_.add(usb, b.now_, false);
		b.tracker_.remove("usb", b.now_ + 100ms);
		check(b.pass(10s).empty(), "a glitch");
	}
	{
		Bench b{};
		b.tracker_.add(radio, b.now_, false);
		check(b.pass(5s) == "+radio", "controller by radio");
		b.tracker_.add(usb, b.now_, false);
		check(b.pass(60s).empty(), "its cable is the same device");
		b.tracker_.remove("radio", b.now_);
		check(b.pass(5s).empty(), "still there by cable");
		b.tracker_.remove("usb", b.now_);
		check(b.pass(5s) == "-usb", "now it is gone");
	}
	{
		Bench b{};
		b.tracker_.add(radio, b.now_, true);
		b.tracker_.remove("radio", b.now_);
		b.pass(300ms);
		b.tracker_.add(usb, b.now_, false);
		check(b.pass(10s).empty() && b.tracker_.find("usb"), "from the radio to the cable");
	}
	{
		Bench b{};
		for(const char* id : {"a", "b", "c"})
			b.tracker_.add(Bench::make(id, Bus::Usb, format("usb:1111:000{}", id), id, "hub"), b.now_, false);
		check(b.pass(1s) == "+a", "a headset with a hub inside is one device");
		b.tracker_.add(Bench::make("d", Bus::Usb, "usb:1111:000d", "d", "hub"), b.now_, false);
		check(b.pass(1s).empty(), "the last part comes late");
		for(const char* id : {"c", "d", "b", "a"})
			b.tracker_.remove(id, b.now_);
		check(b.pass(5s) == "-a", "and leaves as one");
	}
	{
		Bench b{};
		b.tracker_.add(Bench::make("1", Bus::Bluetooth, "name:buds", "Buds"), b.now_, false);
		b.pass(1s);
		b.tracker_.add(Bench::make("2", Bus::Bluetooth, "name:buds", "Buds"), b.now_, false);
		check(b.pass(5s).empty(), "left and right");
		b.tracker_.add(Bench::make("3", Bus::Usb, "usb:1:1", "Buds"), b.now_, false);
		check(b.pass(5s) == "+3", "the same name on another bus is another device");
	}
	{
		Bench b{};
		b.tracker_.add(Bench::make("1", Bus::Usb, "usb:1111:2222"), b.now_, false);
		b.tracker_.add(Bench::make("2", Bus::Usb, "usb:1111:2222"), b.now_, false);
		check(b.pass(5s) == "+1+2", "two equal sticks are two");
	}
	{
		Bench b{};
		b.tracker_.add(radio, b.now_, false);
		check(b.tracker_.set_battery("radio", 80) && !b.tracker_.set_battery("radio", 80), "new, then known");
		check(!b.tracker_.set_battery("radio", 101) && !b.tracker_.set_battery("nobody", 5), "no nonsense");
		const auto alerts{b.tracker_.take(b.now_ + 1s)};
		check(alerts.size() == 1 && alerts[0].device_.battery_ == 80, "in time for the alert");
		b.tracker_.forget("radio");
		check(b.pass(5s).empty(), "the service stopped, not the device");
	}
}

void test_queue() {
	Queue        q{};
	const auto   now{Queue::Clock::now()};
	const Device a{Bench::make("a", Bus::Usb, "a")};
	const Device b{Bench::make("b", Bus::Usb, "b")};
	q.push({.device_ = a, .is_connected_ = true}, now);
	q.push({.device_ = b, .is_connected_ = true}, now);
	q.push({.device_ = a, .is_connected_ = false}, now);
	q.set_battery("b", 50);
	const auto first{q.pop()};
	check(first && first->device_.id_ == "b" && first->device_.battery_ == 50, "in and out again is nothing");
	check(q.is_empty() && !q.pop(), "empty");
	q.push({.device_ = a, .is_connected_ = true}, now);
	q.drop_old(now + 9s);
	check(!q.is_empty(), "still news");
	q.drop_old(now + 11s);
	check(q.is_empty(), "old news");
}

void test_airpods() {
	using Bytes = vector<uint8_t>;
	const auto level = [](const Bytes& packet) { return AirPods::read_battery(packet); };
	const Bytes both{4, 0, 4, 0, 4, 0, 3, 2, 1, 0x64, 2, 1, 4, 1, 0x3f, 2, 1, 8, 1, 0x11, 2, 1};
	check(level(both) == 63, "the lower earbud, not the case");
	check(level({4, 0, 4, 0, 4, 0, 2, 2, 1, 80, 2, 1, 4, 1, 20, 1, 1}) == 80, "one in the ear, one charging");
	check(level({4, 0, 4, 0, 4, 0, 1, 1, 1, 42, 2, 1}) == 42, "headphones");
	check(!level({4, 0, 4, 0, 4, 0, 2, 2, 1, 0, 4, 1, 8, 1, 50, 2, 1}), "no earbud there, only the case");
	check(!level({4, 0, 4, 0, 4, 0, 1, 2, 1, 0, 0, 1}) && !level({4, 0, 4, 0, 4, 0, 1, 2, 1, 101, 2, 1}), "no made-up number");
	check(!level({}) && !level({4, 0, 4, 0, 4, 0}) && !level({4, 0, 4, 0, 4, 0, 0}) && !level({4, 0, 4, 0, 6, 0, 1, 2, 1, 9, 2, 1}),
		"other packets");
	for(size_t n{}; n < both.size(); ++n)
		check(!level({both.begin(), both.begin() + static_cast<ptrdiff_t>(n)}), format("cut off after {}", n));

	check(AirPods::read_address("/org/bluez/hci0/dev_01_23_45_67_89_AB") == array<uint8_t, 6>{0xab, 0x89, 0x67, 0x45, 0x23, 1}, "address");
	for(const string_view bad : {"", "/dev_", "/org/bluez/hci0/dev_01_23_45_67_89_A", "/x/dev_01_23_45_67_89_XY", "/x/dev_01:23:45:67:89:AB"})
		check(!AirPods::read_address(bad), format("no address: {}", bad));

	const auto now{AirPods::Link::Clock::now()};
	const auto open = [&](AirPods::Link& link) {
		int fds[2]{-1, -1};
		check(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, fds) == 0, "socketpair");
		link.ask("x", fds[0], now);
		return fds[1];
	};
	const auto say  = [](int fd, const Bytes& packet) { check(write(fd, packet.data(), packet.size()) > 0, "write"); };
	const auto hear = [](int fd) {
		Bytes         packet(64);
		const ssize_t n{recv(fd, packet.data(), packet.size(), MSG_DONTWAIT)};
		packet.resize(n > 0 ? static_cast<size_t>(n) : 0);
		return packet;
	};
	{
		AirPods::Link link{};
		const int     peer{open(link)};
		check(!link.process(now) && hear(peer).size() == 16 && hear(peer).empty(), "says hello, then waits");
		say(peer, {1, 0, 4, 0, 0, 0, 1, 0});
		check(!link.process(now) && hear(peer).size() == 10, "asks once it is answered");
		say(peer, {4, 0, 4, 0, 6, 0, 0, 0});
		say(peer, both);
		check(link.process(now) == 63 && link.get_id() == "x", "the level");
		check(link.get_poll_fd().fd == -1 && !link.get_deadline() && !link.process(now), "and hangs up");
		::close(peer);
	}
	{
		AirPods::Link link{};
		const int     peer{open(link)};
		(void)link.process(now);
		check(!link.process(now + 7s) && !link.get_deadline(), "gives up");
		::close(peer);
	}
	{
		AirPods::Link link{};
		::close(open(link));
		check(!link.process(now) && link.get_poll_fd().fd == -1 && link.get_deadline() > now, "hung up on: tries again later");
		link.drop("someone else");
		check(link.get_deadline().has_value(), "not meant");
		link.drop("x");
		check(!link.get_deadline(), "dropped");
	}
}

}

int main() {
	test_airpods();
	test_mapping_file();
	test_reading();
	test_tracker();
	test_queue();
	if(failures == 0)
		puts("devices: all passed");
	return failures == 0 ? 0 : 1;
}
