#include <algorithm>
#include <charconv>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <string_view>

#include <poll.h>
#include <systemd/sd-device.h>

#include "backend/devices/source.hpp"
#include "utils/log.hpp"

using namespace std;

namespace {

using Devices::Kind;
using Devices::Detail::Sighting;
using Devices::Usb::Entry;

struct Unref {
	void operator()(sd_device* d) const { sd_device_unref(d); }

	void operator()(sd_device_monitor* m) const { sd_device_monitor_unref(m); }

	void operator()(sd_device_enumerator* e) const { sd_device_enumerator_unref(e); }
};

constexpr int k_max_events{64}; // per wakeup, so that a dock cannot hold up a frame

unique_ptr<sd_device_monitor, Unref> monitor{};
map<string, Entry, less<>>           present{}; // by sysfs path

string_view get_property(sd_device* device, const char* key) {
	const char* value{};
	return sd_device_get_property_value(device, key, &value) >= 0 && value ? string_view{value} : string_view{};
}

string_view get_path(sd_device* device) {
	const char* path{};
	return sd_device_get_syspath(device, &path) >= 0 && path ? string_view{path} : string_view{};
}

uint16_t read_id(string_view text) {
	uint16_t value{};
	from_chars(text.data(), text.data() + text.size(), value, 16);
	return value;
}

// udev writes blanks and special characters as \x20.
string decode(string_view text) {
	string out{};
	for(size_t i{}; i < text.size(); ++i) {
		unsigned code{};
		if(text.substr(i).starts_with("\\x") && i + 4 <= text.size() &&
			from_chars(text.data() + i + 2, text.data() + i + 4, code, 16).ptr == text.data() + i + 4) {
			out += static_cast<char>(code);
			i += 3;
		} else {
			out += text[i];
		}
	}
	return out;
}

optional<Kind> read_sound(string_view form_factor) {
	if(form_factor == "headset")
		return Kind::Headset;
	if(form_factor == "headphone")
		return Kind::Headphones;
	if(form_factor == "speaker")
		return Kind::Speaker;
	if(form_factor == "controller")
		return Kind::Gamepad;
	return {};
}

Entry read_device(sd_device* device) {
	const string_view interfaces{get_property(device, "ID_USB_INTERFACES")};
	Entry             out{};
	out.sighting_.id_  = get_path(device);
	out.sighting_.bus_ = Devices::Bus::Usb;
	auto& traits{out.sighting_.traits_};
	traits.authority_ = Devices::Authority::Usb;
	traits.vendor_    = read_id(get_property(device, "ID_VENDOR_ID"));
	traits.product_   = read_id(get_property(device, "ID_MODEL_ID"));
	traits.name_      = decode(get_property(device, "ID_MODEL_ENC"));
	if(traits.name_.find_first_not_of(' ') == string::npos)
		traits.name_ = get_property(device, "ID_MODEL_FROM_DATABASE");
	traits.reported_ = Devices::read_usb_interfaces(interfaces);
	if(!traits.reported_)
		traits.reported_ = read_sound(get_property(device, "SOUND_FORM_FACTOR"));
	if(!traits.reported_ && (!get_property(device, "ID_MTP_DEVICE").empty() || !get_property(device, "ID_MEDIA_PLAYER").empty()))
		traits.reported_ = Kind::Phone;
	out.is_skipped_ = Devices::is_infrastructure(interfaces) || get_property(device, "ID_INTEGRATION") == "internal" ||
		traits.vendor_ == 0;
	return out;
}

bool is_device(sd_device* device) {
	const char* type{};
	return sd_device_get_devtype(device, &type) >= 0 && type && strcmp(type, "usb_device") == 0;
}

/// @brief Returns the kind an input device gives the USB device it belongs to; its path goes into `owner`.
optional<Kind> read_input(sd_device* device, string& owner) {
	sd_device* parent{}; // borrowed from the child
	if(sd_device_get_parent_with_subsystem_devtype(device, "usb", "usb_device", &parent) < 0)
		return {};
	owner = get_path(parent);
	if(get_property(device, "ID_INPUT_JOYSTICK") == "1")
		return Kind::Gamepad;
	if(get_property(device, "ID_INPUT_KEYBOARD") == "1")
		return Kind::Keyboard;
	if(get_property(device, "ID_INPUT_MOUSE") == "1")
		return Kind::Mouse;
	return {};
}

// Only fills in what the device itself left open; a joystick is always one.
bool refine(Entry& entry, optional<Kind> kind) {
	auto& reported{entry.sighting_.traits_.reported_};
	if(!kind || reported == kind || (reported && *kind != Kind::Gamepad))
		return false;
	reported = kind;
	return true;
}

string_view get_parent(string_view path) {
	return path.substr(0, path.rfind('/'));
}

// Something with a hub inside, like a headset on its dongle, is several devices of one maker behind that hub.
bool is_part_of(const Entry& entry, const Entry& hub) {
	return hub.is_skipped_ && !entry.is_skipped_ && hub.sighting_.traits_.vendor_ == entry.sighting_.traits_.vendor_;
}

void on_device(sd_device* device) {
	sd_device_action_t action{};
	const string       path{get_path(device)};
	if(path.empty() || sd_device_get_action(device, &action) < 0)
		return;
	const char* subsystem{};
	if(sd_device_get_subsystem(device, &subsystem) >= 0 && subsystem && strcmp(subsystem, "input") == 0) {
		string     owner{};
		const auto kind{action == SD_DEVICE_ADD ? read_input(device, owner) : nullopt};
		if(const auto it{present.find(owner)}; it != present.end() && refine(it->second, kind) && !it->second.is_skipped_)
			Devices::Detail::on_updated(it->second.sighting_);
		return;
	}
	if(!is_device(device))
		return;
	if(action == SD_DEVICE_REMOVE) {
		if(const auto it{present.find(path)}; it != present.end()) {
			if(!it->second.is_skipped_)
				Devices::Detail::on_removed(path);
			present.erase(it);
		}
		return;
	}
	if(action != SD_DEVICE_ADD)
		return;
	Entry entry{read_device(device)};
	if(const auto hub{present.find(get_parent(path))}; hub != present.end() && is_part_of(entry, hub->second))
		entry.sighting_.group_ = hub->first;
	if(!entry.is_skipped_)
		Devices::Detail::on_added(entry.sighting_, false);
	present.insert_or_assign(path, std::move(entry));
}

}

namespace Devices::Usb {

vector<Entry> list() {
	vector<Entry>         out{};
	sd_device_enumerator* raw{};
	if(sd_device_enumerator_new(&raw) < 0)
		return out;
	const unique_ptr<sd_device_enumerator, Unref> devices{raw};
	sd_device_enumerator_add_match_subsystem(raw, "usb", 1);
	for(sd_device* d{sd_device_enumerator_get_device_first(raw)}; d; d = sd_device_enumerator_get_device_next(raw))
		if(is_device(d))
			out.push_back(read_device(d));

	raw = {};
	if(sd_device_enumerator_new(&raw) < 0)
		return out;
	const unique_ptr<sd_device_enumerator, Unref> inputs{raw};
	sd_device_enumerator_add_match_subsystem(raw, "input", 1);
	for(sd_device* d{sd_device_enumerator_get_device_first(raw)}; d; d = sd_device_enumerator_get_device_next(raw)) {
		string     owner{};
		const auto kind{read_input(d, owner)};
		if(const auto it{ranges::find(out, owner, [](const Entry& e) -> const string& { return e.sighting_.id_; })};
			it != out.end())
			refine(*it, kind);
	}
	for(Entry& entry : out)
		if(const auto hub{ranges::find(out, get_parent(entry.sighting_.id_), [](const Entry& e) -> string_view { return e.sighting_.id_; })};
			hub != out.end() && is_part_of(entry, *hub))
			entry.sighting_.group_ = hub->sighting_.id_;
	return out;
}

void init() {
	sd_device_monitor* raw{};
	int                r{sd_device_monitor_new(&raw)};
	monitor.reset(raw);
	if(r >= 0)
		r = sd_device_monitor_filter_add_match_subsystem_devtype(raw, "usb", "usb_device");
	if(r >= 0)
		r = sd_device_monitor_filter_add_match_subsystem_devtype(raw, "input", nullptr);
	if(r >= 0)
		r = sd_device_monitor_filter_update(raw);
	// The socket listens from the start; sd_device_monitor_start() is only for an sd-event loop.
	if(r < 0 || sd_device_monitor_get_fd(raw) < 0) {
		Log::logger(Log::LogLevel::Warning, "Devices: no USB events: {}", strerror(-r));
		monitor.reset();
	}
}

void shutdown() {
	monitor.reset();
	present.clear();
}

int get_fd() {
	return monitor ? sd_device_monitor_get_fd(monitor.get()) : -1;
}

void set_present(vector<Entry> entries) {
	for(Entry& entry : entries) {
		if(!entry.is_skipped_)
			Detail::on_added(entry.sighting_, true);
		const string path{entry.sighting_.id_};
		present.insert_or_assign(path, std::move(entry));
	}
}

void process() {
	for(int i{}; monitor && i < k_max_events; ++i) {
		sd_device* raw{};
		if(sd_device_monitor_receive(monitor.get(), &raw) <= 0)
			return;
		const unique_ptr<sd_device, Unref> device{raw};
		on_device(raw);
	}
}

}
