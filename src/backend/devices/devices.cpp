#include "backend/devices/devices.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <utility>

#include "backend/devices/airpods.hpp"
#include "backend/devices/recent.hpp"
#include "backend/devices/source.hpp"
#include "utils/log.hpp"
#include "utils/worker.hpp"

using namespace std;
using namespace std::chrono;

namespace {

using namespace Devices;

constexpr auto   k_quiet{3s}; // the session still starts: what connects now was there before the user
constexpr size_t k_max_recent{40};

Listeners                         listeners{};
Options                           options{};
Rules                             rules{};
Tracker                           tracker{};
Utils::Worker                     worker{};
AirPods::Link                     airpods{};
bool                              is_running{};
Tracker::Clock::time_point        started{};
map<string, Detail::Sighting, less<>> sightings{}; // what is there now, to look at again when an icon changes
vector<Recent::Entry>             recent{};
bool                              has_new_recent{};

Device make_device(const Detail::Sighting& sighting) {
	Identity identity{identify(sighting.traits_, rules, options.icons_)};
	return {
		.id_      = sighting.id_,
		.bus_     = sighting.bus_,
		.key_     = std::move(identity.key_),
		.name_    = std::move(identity.name_),
		.kind_    = identity.kind_,
		.group_   = sighting.group_,
		.battery_ = sighting.battery_,
	};
}

void remember(const Traits& traits) {
	const Identity identity{identify(traits, rules, {})};
	const auto     it{ranges::find(recent, identity.key_, &Recent::Entry::key_)};
	if(it != recent.end()) {
		if(it->name_ == identity.name_ && it->kind_ == identity.kind_)
			return;
		recent.erase(it);
	}
	recent.insert(recent.begin(), {.key_ = identity.key_, .name_ = identity.name_, .kind_ = identity.kind_});
	if(recent.size() > k_max_recent)
		recent.pop_back();
	has_new_recent = true;
}

void save_recent() {
	if(!exchange(has_new_recent, false))
		return;
	worker.post([entries = recent](const stop_token&) -> Utils::Worker::Finish {
		Recent::save(entries);
		return {};
	});
}

void read_rules() {
	rules = {};
	for(const string& path : options.files_) {
		ifstream file{path};
		if(!file)
			continue;
		const string text{istreambuf_iterator<char>{file}, {}};
		for(const size_t line : rules.add(text))
			Log::logger(Log::LogLevel::Warning, "Devices: {}:{} makes no sense", path, line);
	}
}

void start() {
	is_running = true;
	started    = Tracker::Clock::now();
	Usb::init(); // first, so that nothing falls between the list and the events
	worker.post([](const stop_token&) -> Utils::Worker::Finish {
		return [entries = Usb::list()]() mutable {
			if(is_running)
				Usb::set_present(std::move(entries));
		};
	});
	SystemBus::init();
	Jack::init();
}

void stop() {
	if(!exchange(is_running, false))
		return;
	airpods.close();
	Jack::shutdown();
	SystemBus::shutdown();
	Usb::shutdown();
	tracker = {};
	sightings.clear();
	recent.clear();
	has_new_recent = false;
	Recent::remove();
}

// Whatever icon the user chose: this is about how to ask.
bool is_airpods(const Traits& traits) {
	constexpr uint16_t k_apple{0x004c};
	if(traits.authority_ != Authority::Bluetooth || traits.vendor_ != k_apple)
		return false;
	const Kind kind{identify(traits, rules, {}).kind_};
	return kind == Kind::AirPods || kind == Kind::AirPodsPro || kind == Kind::AirPodsMax;
}

string make_fake_id(Kind kind, string_view name) {
	return "fake:" + string{name.empty() ? get_name(kind) : name};
}

}

namespace Devices::Detail {

void on_added(Sighting sighting, bool is_silent) {
	const auto now{Tracker::Clock::now()};
	remember(sighting.traits_);
	const bool is_quiet{is_silent || now - started < k_quiet};
	tracker.add(make_device(sighting), now, is_quiet);
	if(!is_quiet && !sighting.battery_ && sighting.bus_ == Bus::Bluetooth && is_airpods(sighting.traits_))
		airpods.ask(sighting.id_, now);
	const string id{sighting.id_};
	sightings.insert_or_assign(id, std::move(sighting));
}

void on_updated(Sighting sighting) {
	remember(sighting.traits_);
	tracker.update(make_device(sighting));
	const string id{sighting.id_};
	sightings.insert_or_assign(id, std::move(sighting));
}

void on_removed(string_view id) {
	airpods.drop(id);
	tracker.remove(id, Tracker::Clock::now());
	if(const auto it{sightings.find(id)}; it != sightings.end())
		sightings.erase(it);
}

void on_forgotten(string_view id) {
	airpods.drop(id);
	tracker.forget(id);
	if(const auto it{sightings.find(id)}; it != sightings.end())
		sightings.erase(it);
}

void on_battery(string_view id, uint8_t percent) {
	if(tracker.set_battery(id, percent) && listeners.on_battery_)
		listeners.on_battery_(id, percent);
}

void on_known(const Traits& traits) {
	remember(traits);
}

}

namespace Devices {

void init(const Listeners& arg_listeners, Options arg_options) {
	listeners = arg_listeners;
	apply(std::move(arg_options));
}

void apply(Options arg_options) {
	options = std::move(arg_options);
	read_rules();
	if(options.is_on_ != is_running)
		options.is_on_ ? start() : stop();
	for(const auto& [id, sighting] : sightings) {
		remember(sighting.traits_);
		tracker.update(make_device(sighting));
	}
}

void shutdown() {
	listeners = {};
	stop();
	worker.stop();
}

void fake_connect(Kind kind, string_view name, optional<uint8_t> battery) {
	const string id{make_fake_id(kind, name)};
	tracker.forget(id); // so that it can be said again and again
	tracker.add({.id_     = id,
					.bus_     = Bus::Fake,
					.key_     = id,
					.name_    = string{name.empty() ? get_label(kind) : name},
					.kind_    = kind,
					.group_   = {},
					.battery_ = battery},
		Tracker::Clock::now(),
		false);
}

void fake_disconnect(Kind kind, string_view name) {
	const string id{make_fake_id(kind, name)};
	const auto   now{Tracker::Clock::now()};
	if(!tracker.find(id))
		tracker.add({.id_     = id,
						.bus_     = Bus::Fake,
						.key_     = id,
						.name_    = string{name.empty() ? get_label(kind) : name},
						.kind_    = kind,
						.group_   = {},
						.battery_ = {}},
			now,
			true);
	tracker.remove(id, now);
}

void append_poll_fds(vector<pollfd>& out) {
	out.push_back(SystemBus::get_poll_fd());
	out.push_back({.fd = Usb::get_fd(), .events = POLLIN, .revents = 0});
	out.push_back({.fd = worker.get_fd(), .events = POLLIN, .revents = 0});
	out.push_back(airpods.get_poll_fd());
}

optional<steady_clock::time_point> get_next_deadline() {
	const auto a{tracker.get_deadline()};
	const auto b{airpods.get_deadline()};
	return a && b ? min(*a, *b) : a ? a : b;
}

void process(span<const pollfd> ready) {
	if(ready.size() >= 3) {
		if(ready[0].revents != 0)
			SystemBus::process();
		if(ready[1].revents != 0)
			Usb::process();
		if(ready[2].revents != 0)
			worker.process();
	}
	// Not only when its fd is ready: a try can be due.
	if(const auto level{airpods.process(Tracker::Clock::now())})
		Detail::on_battery(string{airpods.get_id()}, *level);
	save_recent();
	for(const Alert& alert : tracker.take(Tracker::Clock::now()))
		if(listeners.on_alert_)
			listeners.on_alert_(alert);
}

}
