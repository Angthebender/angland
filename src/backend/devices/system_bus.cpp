#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <string_view>

#include <systemd/sd-bus.h>

#include "backend/dbus.hpp"
#include "backend/devices/source.hpp"
#include "utils/log.hpp"

using namespace std;

namespace {

using namespace Devices;

constexpr const char* k_bluez{"org.bluez"};
constexpr const char* k_device_iface{"org.bluez.Device1"};
constexpr const char* k_battery_iface{"org.bluez.Battery1"};
constexpr const char* k_upower{"org.freedesktop.UPower"};
constexpr const char* k_upower_path{"/org/freedesktop/UPower"};
constexpr const char* k_upower_device{"org.freedesktop.UPower.Device"};

struct BluetoothDevice {
	Traits            traits_{};
	string            address_{};
	optional<uint8_t> battery_{};
	bool              is_connected_{};
	bool              is_paired_{};
	bool              is_trusted_{};
	bool              is_reported_{}; // on_added() was called for it
};

sd_bus*                             bus{};
map<string, BluetoothDevice, less<>> devices{}; // by D-Bus path
bool                                has_loaded{};

Detail::Sighting make_sighting(const string& path, const BluetoothDevice& device) {
	return {.id_ = path, .bus_ = Bus::Bluetooth, .traits_ = device.traits_, .group_ = {}, .battery_ = device.battery_};
}

int read_device(sd_bus_message* m, BluetoothDevice& device) {
	return DBus::read_dict(m, [&device](string_view key, sd_bus_message* m) -> optional<int> {
		if(key == "Connected")
			return DBus::read_bool(m, device.is_connected_);
		if(key == "Paired")
			return DBus::read_bool(m, device.is_paired_);
		if(key == "Trusted")
			return DBus::read_bool(m, device.is_trusted_);
		string* const text{key == "Alias" ? &device.traits_.name_ : key == "Address" ? &device.address_ : nullptr};
		if(!text && key != "Icon" && key != "Modalias")
			return nullopt;
		string_view value{};
		const int   r{DBus::read_string(m, 's', value)};
		if(r < 0)
			return r;
		if(text)
			*text = value;
		else if(key == "Icon")
			device.traits_.reported_ = read_bluetooth_icon(value);
		else
			read_modalias(value, device.traits_);
		return r;
	});
}

int read_battery(sd_bus_message* m, BluetoothDevice& device) {
	return DBus::read_dict(m, [&device](string_view key, sd_bus_message* m) -> optional<int> {
		if(key != "Percentage")
			return nullopt;
		uint8_t   value{};
		const int r{sd_bus_message_read(m, "v", "y", &value)};
		if(r >= 0)
			device.battery_ = value;
		return r;
	});
}

int read_interfaces(sd_bus_message* m, BluetoothDevice& device, bool& is_device) {
	return DBus::read_ifaces(m, [&](string_view iface, sd_bus_message* m) {
		if(iface == k_device_iface) {
			is_device = true;
			return read_device(m, device);
		}
		if(iface == k_battery_iface)
			return read_battery(m, device);
		return sd_bus_message_skip(m, "a{sv}");
	});
}

// Compares what BlueZ says now with what was reported.
void tell(const string& path, BluetoothDevice& device) {
	// Others are strangers: a sensor some app reads, a device in the middle of pairing.
	const bool is_ours{device.is_paired_ || device.is_trusted_};
	if(is_ours)
		Detail::on_known(device.traits_);
	if(device.is_connected_ && is_ours && !device.is_reported_) {
		device.is_reported_ = true;
		Detail::on_added(make_sighting(path, device), !has_loaded);
		if(!device.battery_)
			SystemBus::look_up_batteries();
	} else if(!device.is_connected_ && device.is_reported_) {
		device.is_reported_ = false;
		device.battery_.reset(); // what it says next time counts
		Detail::on_removed(path);
	} else if(device.is_reported_) {
		// The level first: once on_updated() has stored it, it is no news any more.
		if(device.battery_)
			Detail::on_battery(path, *device.battery_);
		Detail::on_updated(make_sighting(path, device));
	}
}

int on_objects(sd_bus_message* m, void*, sd_bus_error*) {
	if(!sd_bus_message_get_error(m))
		DBus::read_objects(m, [](sd_bus_message* m, string_view path) {
			BluetoothDevice device{};
			bool            is_device{};
			const int       r{read_interfaces(m, device, is_device)};
			if(r >= 0 && is_device) {
				const auto it{devices.insert_or_assign(string{path}, std::move(device)).first};
				tell(it->first, it->second);
			}
			return r;
		});
	has_loaded = true;
	return 0;
}

int on_added(sd_bus_message* m, void*, sd_bus_error*) {
	const char* path{};
	if(sd_bus_message_read(m, "o", &path) < 0)
		return 0;
	const auto      old{devices.find(string_view{path})};
	BluetoothDevice device{old == devices.end() ? BluetoothDevice{} : old->second};
	bool            is_device{old != devices.end()};
	if(read_interfaces(m, device, is_device) >= 0 && is_device) {
		const auto it{devices.insert_or_assign(path, std::move(device)).first};
		tell(it->first, it->second);
	}
	return 0;
}

int on_removed(sd_bus_message* m, void*, sd_bus_error*) {
	const char* path{};
	if(sd_bus_message_read(m, "o", &path) < 0)
		return 0;
	const auto it{devices.find(string_view{path})};
	if(it == devices.end() || sd_bus_message_enter_container(m, SD_BUS_TYPE_ARRAY, "s") < 0)
		return 0;
	for(const char* iface{}; sd_bus_message_read(m, "s", &iface) > 0;)
		if(strcmp(iface, k_device_iface) == 0) {
			if(it->second.is_reported_)
				Detail::on_removed(it->first);
			devices.erase(it);
			break;
		}
	return 0;
}

int on_changed(sd_bus_message* m, void*, sd_bus_error*) {
	const char* iface{};
	const char* path{sd_bus_message_get_path(m)};
	const auto  it{path ? devices.find(string_view{path}) : devices.end()};
	if(it == devices.end() || sd_bus_message_read(m, "s", &iface) < 0)
		return 0;
	const bool is_battery{strcmp(iface, k_battery_iface) == 0};
	if((is_battery ? read_battery(m, it->second) : read_device(m, it->second)) >= 0)
		tell(it->first, it->second);
	return 0;
}

template<typename... Args>
void call(const char* service, const char* path, const char* iface, const char* member, sd_bus_message_handler_t on_reply,
	const char* types, Args... args) {
	sd_bus_message* m{};
	if(sd_bus_message_new_method_call(bus, &m, service, path, iface, member) >= 0) {
		sd_bus_message_set_auto_start(m, 0); // a computer without Bluetooth does not get it from us
		if(sd_bus_message_append(m, types, args...) >= 0)
			sd_bus_call_async(bus, nullptr, m, on_reply, nullptr, 0);
	}
	sd_bus_message_unref(m);
}

void load() {
	has_loaded = false;
	call(k_bluez, "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", on_objects, "");
}

int on_owner(sd_bus_message* m, void*, sd_bus_error*) {
	const char* name{};
	const char* before{};
	const char* after{};
	if(sd_bus_message_read(m, "sss", &name, &before, &after) < 0)
		return 0;
	for(const auto& [path, device] : devices)
		if(device.is_reported_)
			Detail::on_forgotten(path);
	devices.clear();
	if(*after)
		load();
	return 0;
}

// ---- UPower -----------------------------------------------------------------

string to_plain_address(string_view text) {
	string out{};
	for(const char c : text)
		if(isxdigit(static_cast<unsigned char>(c)))
			out += static_cast<char>(tolower(static_cast<unsigned char>(c)));
		else if(c != ':' && c != '-' && c != '_')
			return {};
	return out.size() == 12 ? out : string{};
}

int on_power_device(sd_bus_message* m, void*, sd_bus_error*) {
	if(sd_bus_message_get_error(m))
		return 0;
	string   serial{}, native{};
	double   percentage{};
	uint32_t level{1}; // 1: the percentage is a real one; else only "low", "high" and so on are known
	bool     is_present{};
	bool     is_supply{true}; // the computer's own battery
	DBus::read_dict(m, [&](string_view key, sd_bus_message* m) -> optional<int> {
		if(key == "Percentage")
			return sd_bus_message_read(m, "v", "d", &percentage);
		if(key == "BatteryLevel")
			return sd_bus_message_read(m, "v", "u", &level);
		if(key == "IsPresent")
			return DBus::read_bool(m, is_present);
		if(key == "PowerSupply")
			return DBus::read_bool(m, is_supply);
		if(key != "Serial" && key != "NativePath")
			return nullopt;
		string_view value{};
		const int   r{DBus::read_string(m, 's', value)};
		(key == "Serial" ? serial : native) = value;
		return r;
	});
	if(!is_present || is_supply || level != 1 || percentage <= 0. || percentage > 100.)
		return 0;
	const auto   percent{static_cast<uint8_t>(percentage + .5)};
	const string address{to_plain_address(serial)};
	for(const auto& [path, device] : devices)
		if(device.is_reported_ && ((!address.empty() && to_plain_address(device.address_) == address) || native == path)) {
			Detail::on_battery(path, percent);
			return 0;
		}
	// One of a USB device lies below it in sysfs.
	if(native.empty() || native.contains('/'))
		return 0;
	char resolved[PATH_MAX]{};
	if(!realpath(("/sys/class/power_supply/" + native).c_str(), resolved))
		return 0;
	for(string path{resolved}; path.size() > 1; path.resize(path.rfind('/')))
		Detail::on_battery(path, percent);
	return 0;
}

void read_power_device(const char* path) {
	call(k_upower, path, DBus::k_props_iface, "GetAll", on_power_device, "s", k_upower_device);
}

int on_power_devices(sd_bus_message* m, void*, sd_bus_error*) {
	if(sd_bus_message_get_error(m) || sd_bus_message_enter_container(m, SD_BUS_TYPE_ARRAY, "o") < 0)
		return 0;
	for(const char* path{}; sd_bus_message_read(m, "o", &path) > 0;)
		read_power_device(path);
	return 0;
}

int on_power_added(sd_bus_message* m, void*, sd_bus_error*) {
	if(const char* path{}; sd_bus_message_read(m, "o", &path) >= 0)
		read_power_device(path);
	return 0;
}

void match(const string& rule, sd_bus_message_handler_t handler) {
	sd_bus_add_match_async(bus, nullptr, rule.c_str(), handler, nullptr, nullptr);
}

void stop(string_view why) {
	Log::logger(Log::LogLevel::Warning, "Devices: no system bus: {}", why);
	SystemBus::shutdown();
}

}

namespace Devices::SystemBus {

void init() {
	if(const int r{sd_bus_open_system(&bus)}; r < 0) {
		bus = nullptr;
		Log::logger(Log::LogLevel::Warning, "Devices: no system bus: {}", strerror(-r));
		return;
	}
	const string bluez{"type='signal',sender='org.bluez',"};
	const string changed{bluez + "interface='org.freedesktop.DBus.Properties',member='PropertiesChanged',arg0="};
	const string objects{bluez + "interface='org.freedesktop.DBus.ObjectManager',member="};
	match(DBus::owner_rule(k_bluez), on_owner);
	match(changed + "'org.bluez.Device1'", on_changed);
	match(changed + "'org.bluez.Battery1'", on_changed);
	match(objects + "'InterfacesAdded'", on_added);
	match(objects + "'InterfacesRemoved'", on_removed);
	match("type='signal',sender='org.freedesktop.UPower',interface='org.freedesktop.UPower',member='DeviceAdded'",
		on_power_added);
	load();
}

void shutdown() {
	bus = sd_bus_flush_close_unref(bus);
	for(const auto& [path, device] : devices)
		if(device.is_reported_)
			Detail::on_forgotten(path);
	devices.clear();
	has_loaded = false;
}

pollfd get_poll_fd() {
	if(!bus)
		return {.fd = -1, .events = 0, .revents = 0};
	const int events{sd_bus_get_events(bus)};
	return {.fd = sd_bus_get_fd(bus), .events = static_cast<short>(events > 0 ? events : POLLIN), .revents = 0};
}

void process() {
	int r{};
	while(bus && (r = sd_bus_process(bus, nullptr)) > 0) {
	}
	if(r < 0)
		stop(strerror(-r));
}

void look_up_batteries() {
	if(bus)
		call(k_upower, k_upower_path, k_upower, "EnumerateDevices", on_power_devices, "");
}

}
