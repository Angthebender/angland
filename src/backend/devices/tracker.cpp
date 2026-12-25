#include "backend/devices/tracker.hpp"

#include <algorithm>
#include <utility>

using namespace std;
using namespace std::chrono;

namespace Devices {

namespace {

constexpr auto k_settle{500ms};  // everything a device registers arrives within this
constexpr auto k_leave{900ms};   // a device that starts over is back by then
constexpr auto k_unfold{2s};     // a hub inside a device shows what is behind it by then
constexpr auto k_together{10s};  // the second half of a Bluetooth headset may take this long

// The same device, seen twice: a controller over Bluetooth and its cable, a headset with a classic and an LE side.
bool is_same(const Device& a, const Device& b, Tracker::Clock::duration apart) {
	if(a.bus_ == Bus::Fake || b.bus_ == Bus::Fake)
		return false;
	if(a.bus_ != b.bus_)
		return a.key_ == b.key_ && !a.key_.starts_with("name:");
	return a.bus_ == Bus::Bluetooth && a.name_ == b.name_ && apart < k_together;
}

}

Tracker::Entry* Tracker::get(string_view id) {
	const auto it{ranges::find(entries_, id, [](const Entry& e) -> string_view { return e.device_.id_; })};
	return it == entries_.end() ? nullptr : &*it;
}

void Tracker::erase(string_view id) {
	erase_if(entries_, [id](const Entry& e) { return e.device_.id_ == id; });
}

const Device* Tracker::find(string_view id) const {
	const auto it{ranges::find(entries_, id, [](const Entry& e) -> string_view { return e.device_.id_; })};
	return it == entries_.end() ? nullptr : &it->device_;
}

void Tracker::add(Device device, Clock::time_point now, bool is_silent) {
	if(Entry* const old{get(device.id_)}) {
		if(old->state_ != State::Leaving) {
			update(device);
			return;
		}
		if(old->device_.key_ == device.key_) { // it only started over
			old->state_ = State::Present;
			update(device);
			return;
		}
		erase(device.id_); // another device in the same port
	}
	// It started over and got a new address, like a controller that changes its mode.
	if(const auto back{ranges::find_if(entries_,
		   [&](const Entry& e) {
			   return e.state_ == State::Leaving && e.device_.bus_ == device.bus_ && e.device_.key_ == device.key_;
		   })};
		back != entries_.end()) {
		back->device_ = std::move(device);
		back->state_  = State::Present;
		return;
	}
	if(!device.group_.empty())
		for(Entry& e : entries_)
			if(e.device_.group_ == device.group_ && now - e.since_ < k_unfold) {
				if(e.state_ == State::Arriving && e.device_.kind_ == Kind::Other && device.kind_ != Kind::Other) {
					e.device_.kind_ = device.kind_;
					e.device_.name_ = device.name_;
					e.device_.key_  = device.key_;
				}
				return;
			}
	Entry entry{.device_ = std::move(device),
		.state_          = is_silent ? State::Present : State::Arriving,
		.deadline_       = now + k_settle,
		.since_          = now,
		.twin_           = {}};
	for(Entry& e : entries_)
		if(e.twin_.empty() && is_same(e.device_, entry.device_, now - e.since_)) {
			// It replaces one that is about to be announced as gone: the cable came before the radio went, or after.
			if(e.state_ == State::Leaving) {
				e.device_ = std::move(entry.device_);
				e.state_  = State::Present;
				return;
			}
			e.twin_      = entry.device_.id_;
			entry.twin_  = e.device_.id_;
			entry.state_ = State::Present;
			break;
		}
	entries_.push_back(std::move(entry));
}

void Tracker::update(const Device& device) {
	Entry* const e{get(device.id_)};
	if(!e)
		return;
	const auto battery{device.battery_ ? device.battery_ : e->device_.battery_};
	e->device_          = device;
	e->device_.battery_ = battery;
}

void Tracker::remove(string_view id, Clock::time_point now) {
	Entry* const e{get(id)};
	if(!e || e->state_ == State::Leaving)
		return;
	if(!e->twin_.empty()) {
		if(Entry* const twin{get(e->twin_)})
			twin->twin_.clear();
		erase(id);
		return;
	}
	if(e->state_ == State::Arriving) { // gone before anyone heard of it
		erase(id);
		return;
	}
	e->state_    = State::Leaving;
	e->deadline_ = now + k_leave;
}

void Tracker::forget(string_view id) {
	if(const Entry* const e{get(id)}; e && !e->twin_.empty())
		if(Entry* const twin{get(e->twin_)})
			twin->twin_.clear();
	erase(id);
}

bool Tracker::set_battery(string_view id, uint8_t percent) {
	Entry* const e{get(id)};
	if(!e || percent > 100 || e->device_.battery_ == percent)
		return false;
	e->device_.battery_ = percent;
	if(Entry* const twin{get(e->twin_)}; twin && !e->twin_.empty())
		twin->device_.battery_ = percent;
	return true;
}

vector<Alert> Tracker::take(Clock::time_point now) {
	vector<Alert> out{};
	for(Entry& e : entries_) {
		if(e.state_ == State::Present || now < e.deadline_)
			continue;
		out.push_back({.device_ = e.device_, .is_connected_ = e.state_ == State::Arriving});
		if(e.state_ == State::Arriving)
			e.state_ = State::Present;
	}
	for(const Alert& alert : out)
		if(!alert.is_connected_)
			erase(alert.device_.id_);
	return out;
}

optional<Tracker::Clock::time_point> Tracker::get_deadline() const {
	optional<Clock::time_point> next{};
	for(const Entry& e : entries_)
		if(e.state_ != State::Present)
			next = next ? min(*next, e.deadline_) : e.deadline_;
	return next;
}

}
