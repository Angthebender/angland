#include "backend/bluetooth/bluetooth.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string_view>
#include <vector>

#include <fcntl.h>
#include <linux/rfkill.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

#include "backend/dbus.hpp"
#include "backend/timer.hpp"
#include "utils/log.hpp"
#include "utils/memory.hpp"

using namespace std;
using namespace std::chrono_literals;

namespace Bluetooth {

namespace {

constexpr const char* k_service{"org.bluez"};
constexpr char        k_adapter_iface[]{"org.bluez.Adapter1"};
constexpr char        k_device_iface[]{"org.bluez.Device1"};
constexpr char        k_battery_iface[]{"org.bluez.Battery1"};
constexpr const char* k_agent_path{"/org/angland/bluetooth/agent"};

constexpr uint64_t k_connect_timeout_us{30'000'000};
constexpr uint64_t k_pair_timeout_us{90'000'000}; // pairing may wait on a button press at the device
constexpr auto     k_scan_duration{12s};
constexpr auto     k_power_retry_delay{500ms};
constexpr auto     k_first_retry{1s};
constexpr auto     k_last_retry{60s};

using Path    = array<char, 64>; // "/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF" needs 38
using Address = array<char, 17>;

struct Entry {
	Address         address{};
	array<char, 63> name{};
	uint8_t         name_size{}; // 0 while the device only has its address for a name
	Kind            kind{};
	int8_t          battery{-1};
	bool            is_paired{};
	bool            is_connected{};
	bool            is_busy{};
	bool            is_canceled{}; // by the user, so its failure is no news

	[[nodiscard]] string_view get_address() const { return {address.data(), address.size()}; }

	[[nodiscard]] string_view get_name() const {
		return name_size ? string_view{name.data(), name_size} : get_address();
	}
};

sd_bus*  bus{};
uint32_t generation{}; // bumped on every reload, so replies to an earlier load are dropped
Path     adapter{};    // empty while there is none
bool     has_owner{};
bool     is_wanted{}; // between start and stop
bool     is_powered{};
bool     is_blocked{};
bool     is_scanning{};
bool     has_loaded{}; // BlueZ told what there is, or is not running
bool     has_power_retry{};
Error    error{};
Address  error_address{}; // all zero if it is about no device

optional<bool> wanted_power{}; // while the adapter switches

chrono::seconds    retry_delay{k_first_retry};
Timer::EventHandle retry_timer{}; // to look for the system bus again
Update   changes{};

array<char, 64> owner{}; // unique name of BlueZ, the only caller the agent answers

vector<Entry>  entries;
vector<Device> devices;

array<sd_bus_slot*, 6> match_slots{};
sd_bus_slot*           agent_slot{};
uint64_t               pairing{}; // packed address of the device the agent answers for, 0 if none
uint64_t               job{};     // the same until it has also connected; stop() waits for that

Ask             ask{};
sd_bus_message* question{}; // the call of BlueZ that waits for the answer
array<char, 17> code{};     // zero-terminated
uint8_t         typed{};

Timer::EventHandle scan_timer{};
Timer::EventHandle power_timer{};

void (*listener)(Update){};
void (*pairing_listener)(Pairing, const Device&){};

/// @brief Told once the bus is done with, as the listener may open or close a page and with it this backend.
struct News {
	Pairing what{};
	Entry   about{};
};

optional<News> news{};

using Utils::release;

void mark(Update u) {
	changes = changes | u;
}

template<typename T>
void assign(T& dst, T value, Update u) {
	if(dst == value)
		return;
	dst = value;
	mark(u);
}

void fail(Error e, const Entry* about = nullptr) {
	error         = e;
	error_address = about ? about->address : Address{};
	mark(Update::Error);
}

Device to_device(const Entry& e) {
	return {
		.name         = e.get_name(),
		.address      = e.get_address(),
		.kind         = e.kind,
		.battery      = e.battery,
		.is_paired    = e.is_paired,
		.is_connected = e.is_connected,
		.is_busy      = e.is_busy,
	};
}

uint64_t pack(string_view address) {
	uint64_t value{};
	for(const char c : address) {
		const char lower{static_cast<char>(c | 0x20)};
		if(c >= '0' && c <= '9')
			value = value << 4 | static_cast<uint64_t>(c - '0');
		else if(lower >= 'a' && lower <= 'f')
			value = value << 4 | static_cast<uint64_t>(lower - 'a' + 10);
	}
	return value;
}

// Replies carry the low 16 bits of the generation above a 48-bit address.
void* tag(uint64_t address = 0) {
	static_assert(sizeof(uintptr_t) >= sizeof(uint64_t));
	return reinterpret_cast<void*>(static_cast<uintptr_t>(generation & 0xffff) << 48 | address);
}

bool is_current(const void* userdata) {
	return reinterpret_cast<uintptr_t>(userdata) >> 48 == (generation & 0xffff);
}

Entry* find_entry(uint64_t address) {
	const auto it{ranges::find_if(entries, [&](const Entry& e) { return pack(e.get_address()) == address; })};
	return it == entries.end() ? nullptr : &*it;
}

Entry* find_entry(const void* userdata) {
	return find_entry(reinterpret_cast<uintptr_t>(userdata) & 0xffff'ffff'ffff);
}

Entry* find_entry(string_view address) {
	const auto it{ranges::find(entries, address, &Entry::get_address)};
	return it == entries.end() ? nullptr : &*it;
}

Path device_path(const Entry& e) {
	Path  path{};
	auto* out{format_to_n(path.data(), path.size() - 1, "{}/dev_", adapter.data()).out};
	for(const char c : e.address)
		if(out < path.end() - 1)
			*out++ = c == ':' ? '_' : c;
	return path;
}

// Returns the address of a device object directly under the adapter.
optional<Address> address_of(string_view path) {
	const string_view parent{adapter.data()};
	if(parent.empty() || !path.starts_with(parent))
		return nullopt;
	path.remove_prefix(parent.size());
	if(!path.starts_with("/dev_") || path.size() != 5 + Address{}.size())
		return nullopt;
	path.remove_prefix(5);
	Address address{};
	for(size_t i{}; i < address.size(); ++i)
		address[i] = path[i] == '_' ? ':' : path[i];
	return address;
}

// BlueZ falls back to the address, dashed, when a device has no name.
bool is_address_like(string_view s) {
	if(s.size() != Address{}.size())
		return false;
	for(size_t i{}; i < s.size(); ++i)
		if(i % 3 == 2 ? !strchr(":-_", s[i]) : !isxdigit(static_cast<unsigned char>(s[i])))
			return false;
	return true;
}

void set_name(Entry& e, string_view name) {
	if(is_address_like(name))
		name = {};
	size_t size{min(name.size(), e.name.size())};
	// Cut on a UTF-8 boundary.
	while(size < name.size() && size > 0 && (static_cast<unsigned char>(name[size]) & 0xc0) == 0x80)
		--size;
	name = name.substr(0, size);
	if(e.get_name() == name || (name.empty() && e.name_size == 0))
		return;
	ranges::copy(name, e.name.begin());
	e.name_size = static_cast<uint8_t>(size);
	mark(Update::Devices);
}

Kind kind_of(string_view icon) {
	if(icon.starts_with("audio-head"))
		return Kind::Headphones;
	if(icon == "audio-card" || icon == "audio-speakers")
		return Kind::Speaker;
	if(icon == "input-keyboard")
		return Kind::Keyboard;
	if(icon == "input-mouse" || icon == "input-tablet")
		return Kind::Mouse;
	if(icon == "input-gaming")
		return Kind::Gamepad;
	if(icon == "phone")
		return Kind::Phone;
	if(icon == "computer")
		return Kind::Computer;
	return Kind::Other;
}

Error to_error(const sd_bus_error* e) {
	if(sd_bus_error_has_names(e,
		   SD_BUS_ERROR_ACCESS_DENIED,
		   "org.bluez.Error.NotAuthorized",
		   "org.bluez.Error.NotPermitted"))
		return Error::Denied;
	if(sd_bus_error_has_name(e, "org.bluez.Error.Blocked"))
		return Error::Blocked;
	if(sd_bus_error_has_names(e,
		   "org.bluez.Error.AuthenticationFailed",
		   "org.bluez.Error.AuthenticationCanceled",
		   "org.bluez.Error.AuthenticationRejected",
		   "org.bluez.Error.AuthenticationTimeout",
		   "org.bluez.Error.Rejected",
		   "org.bluez.Error.Canceled"))
		return Error::AuthFailed;
	if(sd_bus_error_has_names(e, SD_BUS_ERROR_UNKNOWN_OBJECT, "org.bluez.Error.DoesNotExist"))
		return Error::NotFound;
	const string_view message{e->message ? e->message : ""};
	if(message.contains("page-timeout") || message.contains("Page Timeout") || message.contains("Host is down"))
		return Error::NotFound;
	return Error::Failed;
}

// Returns true, after logging and recording the failure, if m is an error reply.
bool check_reply(sd_bus_message* m, string_view what, const Entry* about = nullptr) {
	const sd_bus_error* e{sd_bus_message_get_error(m)};
	if(!e)
		return false;
	Log::logger(Log::LogLevel::Warning, "Bluetooth: {} failed: {}", what, e->message ? e->message : e->name);
	fail(to_error(e), about);
	return true;
}

int on_action(sd_bus_message* m, void* userdata, sd_bus_error* /*error*/) {
	if(is_current(userdata))
		check_reply(m, "request");
	return 0;
}

bool send(sd_bus_message*    m,
	sd_bus_message_handler_t on_reply,
	void*                    userdata,
	string_view              what,
	uint64_t                 timeout_us = 0) {
	int r{m ? sd_bus_call_async(bus, nullptr, m, on_reply, userdata, timeout_us) : -ENOMEM};
	sd_bus_message_unref(m);
	if(r >= 0)
		r = sd_bus_flush(bus);
	if(r >= 0)
		return true;
	Log::logger(Log::LogLevel::Warning, "Bluetooth: sending {} failed: {}", what, strerror(-r));
	return false;
}

template<typename... Args>
bool call(const char*        path,
	const char*              iface,
	const char*              member,
	sd_bus_message_handler_t on_reply,
	void*                    userdata,
	uint64_t                 timeout_us,
	const char*              types,
	Args... args) {
	sd_bus_message* m{};
	if(sd_bus_message_new_method_call(bus, &m, k_service, path, iface, member) >= 0) {
		sd_bus_message_set_auto_start(m, 0);
		if(sd_bus_message_append(m, types, args...) < 0)
			m = sd_bus_message_unref(m);
	}
	return send(m, on_reply, userdata, member, timeout_us);
}

bool set_property(const char* path,
	const char*               iface,
	const char*               name,
	bool                      value,
	sd_bus_message_handler_t  on_reply,
	void*                     userdata) {
	return call(path, DBus::k_props_iface, "Set", on_reply, userdata, 0, "ssv", iface, name, "b", value ? 1 : 0);
}

using DBus::read_bool;
using DBus::read_dict;
using DBus::read_ifaces;
using DBus::read_objects;
using DBus::read_string;

void stop_scan(bool should_tell_bluez) {
	Timer::cancel(scan_timer);
	if(!is_scanning)
		return;
	is_scanning = false;
	mark(Update::State);
	if(should_tell_bluez)
		call(adapter.data(), k_adapter_iface, "StopDiscovery", on_action, tag(), 0, "");
}

int read_adapter(sd_bus_message* m) {
	return read_dict(m, [](string_view key, sd_bus_message* m) -> optional<int> {
		if(key == "Powered") {
			bool      value{};
			const int r{read_bool(m, value)};
			assign(is_powered, value, Update::State);
			if(wanted_power == value)
				assign(wanted_power, optional<bool>{}, Update::State);
			if(!is_powered)
				stop_scan(false);
			return r;
		}
		if(key == "PowerState") {
			string_view value;
			const int   r{read_string(m, 's', value)};
			assign(is_blocked, value == "off-blocked", Update::State);
			return r;
		}
		if(key == "Discovering") {
			bool      value{};
			const int r{read_bool(m, value)};
			if(!value)
				stop_scan(false);
			return r;
		}
		return nullopt;
	});
}

int read_device(Entry& e, sd_bus_message* m) {
	return read_dict(m, [&](string_view key, sd_bus_message* m) -> optional<int> {
		if(key == "Alias") {
			string_view value;
			const int   r{read_string(m, 's', value)};
			set_name(e, value);
			return r;
		}
		if(key == "Icon") {
			string_view value;
			const int   r{read_string(m, 's', value)};
			assign(e.kind, kind_of(value), Update::Devices);
			return r;
		}
		if(key == "Paired" || key == "Connected") {
			bool      value{};
			const int r{read_bool(m, value)};
			assign(key == "Paired" ? e.is_paired : e.is_connected, value, Update::Devices);
			return r;
		}
		return nullopt;
	});
}

int read_battery(Entry& e, sd_bus_message* m) {
	return read_dict(m, [&](string_view key, sd_bus_message* m) -> optional<int> {
		if(key != "Percentage")
			return nullopt;
		uint8_t   value{};
		const int r{sd_bus_message_read(m, "v", "y", &value)};
		assign(e.battery, static_cast<int8_t>(min<uint8_t>(value, 100)), Update::Devices);
		return r;
	});
}

Entry* get_or_add(string_view path) {
	const optional<Address> address{address_of(path)};
	if(!address)
		return nullptr;
	const string_view key{address->data(), address->size()};
	if(Entry * e{find_entry(key)})
		return e;
	entries.push_back({.address = *address});
	mark(Update::Devices);
	return &entries.back();
}

// Reads one interface of an object; adapters are only adopted when is_adapter_pass is set.
int read_iface(string_view path, string_view iface, sd_bus_message* m, bool is_adapter_pass) {
	if(iface == k_adapter_iface && is_adapter_pass) {
		if(adapter[0] == '\0' && path.size() < adapter.size()) {
			ranges::copy(path, adapter.begin());
			mark(Update::State);
		}
		if(path == adapter.data())
			return read_adapter(m);
	}
	if(!is_adapter_pass && (iface == k_device_iface || iface == k_battery_iface))
		if(Entry * e{get_or_add(path)})
			return iface == k_device_iface ? read_device(*e, m) : read_battery(*e, m);
	return sd_bus_message_skip(m, "a{sv}");
}

int read_pass(sd_bus_message* m, bool is_adapter_pass) {
	return read_objects(m, [&](sd_bus_message* m, string_view path) {
		return read_ifaces(m,
			[&](string_view iface, sd_bus_message* m) { return read_iface(path, iface, m, is_adapter_pass); });
	});
}

int on_objects(sd_bus_message* m, void* userdata, sd_bus_error* /*error*/) {
	if(!is_current(userdata))
		return 0;
	assign(has_loaded, true, Update::State);
	if(const sd_bus_error* e{sd_bus_message_get_error(m)}) {
		if(!sd_bus_error_has_names(e, SD_BUS_ERROR_SERVICE_UNKNOWN, SD_BUS_ERROR_NAME_HAS_NO_OWNER))
			Log::logger(Log::LogLevel::Warning,
				"Bluetooth: reading BlueZ failed: {}",
				e->message ? e->message : e->name);
		return 0;
	}
	// The objects come in no order, so the adapter is picked before its devices are read.
	int r{read_pass(m, true)};
	if(r >= 0)
		r = sd_bus_message_rewind(m, 1);
	if(r >= 0)
		r = read_pass(m, false);
	if(r < 0)
		Log::logger(Log::LogLevel::Warning, "Bluetooth: malformed object list: {}", strerror(-r));
	if(adapter[0] == '\0')
		Log::logger(Log::LogLevel::Debug, "Bluetooth: no adapter");
	return 0;
}

int reject(sd_bus_message* m) {
	return sd_bus_reply_method_errorf(m, "org.bluez.Error.Rejected", "refused");
}

void drop_question(bool should_reject) {
	if(should_reject && question)
		reject(question);
	question = sd_bus_message_unref(question);
	explicit_bzero(code.data(), code.size());
	typed = 0;
	assign(ask, Ask::None, Update::Prompt);
}

void drop_agent(bool should_unregister) {
	if(!agent_slot)
		return;
	drop_question(should_unregister);
	agent_slot = sd_bus_slot_unref(agent_slot);
	pairing    = 0;
	if(should_unregister && bus && has_owner)
		call("/org/bluez", "org.bluez.AgentManager1", "UnregisterAgent", nullptr, nullptr, 0, "o", k_agent_path);
}

void clear_state() {
	++generation;
	stop_scan(false);
	Timer::cancel(power_timer);
	drop_agent(false);
	adapter         = {};
	is_powered      = false;
	is_blocked      = false;
	has_power_retry = false;
	has_loaded      = false;
	wanted_power.reset();
	if(const Entry* const e{find_entry(exchange(job, 0))})
		news = {.what = Pairing::Failed, .about = *e};
	entries.clear();
	mark(Update::State | Update::Devices);
}

void reload() {
	clear_state();
	if(has_owner)
		call("/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", on_objects, tag(), 0, "");
	else
		has_loaded = true;
}

int on_added(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	const char* path{};
	if(sd_bus_message_read(m, "o", &path) < 0)
		return 0;
	// An adapter's own signal comes before those of its devices.
	read_ifaces(m,
		[&](string_view iface, sd_bus_message* m) { return read_iface(path, iface, m, iface == k_adapter_iface); });
	return 0;
}

int on_removed(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	const char* path{};
	if(sd_bus_message_read(m, "o", &path) < 0 || sd_bus_message_enter_container(m, SD_BUS_TYPE_ARRAY, "s") < 0)
		return 0;
	const optional<Address> address{address_of(path)};
	const char*             name{};
	while(sd_bus_message_read(m, "s", &name) > 0) {
		const string_view iface{name};
		if(iface == k_adapter_iface && adapter.data() == string_view{path}) {
			reload();
			return 0;
		}
		Entry* const e{address ? find_entry(string_view{address->data(), address->size()}) : nullptr};
		if(!e)
			continue;
		if(iface == k_device_iface) {
			entries.erase(entries.begin() + (e - entries.data()));
			mark(Update::Devices);
		} else if(iface == k_battery_iface)
			assign(e->battery, int8_t{-1}, Update::Devices);
	}
	return 0;
}

int on_properties(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	const string_view path{sd_bus_message_get_path(m)};
	const char*       name{};
	if(sd_bus_message_read(m, "s", &name) < 0)
		return 0;
	if(const string_view iface{name}; iface == k_adapter_iface) {
		if(path == adapter.data())
			read_adapter(m);
	} else if(Entry * e{get_or_add(path)}) {
		iface == k_device_iface ? read_device(*e, m) : read_battery(*e, m);
	}
	return 0;
}

void set_owner(const char* name) {
	owner     = {};
	has_owner = name && *name && strlen(name) < owner.size();
	if(has_owner)
		strcpy(owner.data(), name);
}

int on_owner(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	const char* name{};
	const char* old_owner{};
	const char* new_owner{};
	if(sd_bus_message_read(m, "sss", &name, &old_owner, &new_owner) < 0)
		return 0;
	set_owner(new_owner);
	Log::logger(Log::LogLevel::Debug, "Bluetooth: BlueZ {}", has_owner ? "appeared" : "vanished");
	reload();
	return 0;
}

int on_probe(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	const char* name{};
	if(!sd_bus_message_is_method_error(m, nullptr) && sd_bus_message_read(m, "s", &name) >= 0)
		set_owner(name);
	reload();
	if(!has_owner)
		Log::logger(Log::LogLevel::Debug, "Bluetooth: BlueZ is not running");
	retry_delay = k_first_retry;
	return 0;
}

bool add_match(const char* rule, sd_bus_message_handler_t handler) {
	const auto slot{ranges::find(match_slots, nullptr)};
	const int  r{
		slot == match_slots.end() ? -ENOSPC : sd_bus_add_match_async(bus, &*slot, rule, handler, nullptr, nullptr)};
	if(r < 0)
		Log::logger(Log::LogLevel::Warning, "Bluetooth: adding match failed: {}", strerror(-r));
	return r >= 0;
}

void drop_matches() {
	for(sd_bus_slot*& slot : match_slots)
		slot = sd_bus_slot_unref(slot);
}

// The matches follow the well-known name, so they outlive BlueZ restarts.
bool subscribe() {
	return add_match(DBus::owner_rule(k_service).c_str(), on_owner) &&
		add_match("type='signal',sender='org.bluez',path='/',"
				  "interface='org.freedesktop.DBus.ObjectManager',member='InterfacesAdded'",
			on_added) &&
		add_match("type='signal',sender='org.bluez',path='/',"
				  "interface='org.freedesktop.DBus.ObjectManager',member='InterfacesRemoved'",
			on_removed)
		// Media objects change often during playback, so only these interfaces are watched.
		&& add_match("type='signal',sender='org.bluez',interface='org.freedesktop.DBus.Properties',"
					 "member='PropertiesChanged',arg0='org.bluez.Adapter1'",
			   on_properties) &&
		add_match("type='signal',sender='org.bluez',interface='org.freedesktop.DBus.Properties',"
				  "member='PropertiesChanged',arg0='org.bluez.Device1'",
			on_properties) &&
		add_match("type='signal',sender='org.bluez',interface='org.freedesktop.DBus.Properties',"
				  "member='PropertiesChanged',arg0='org.bluez.Battery1'",
			on_properties);
}

void notify() {
	if(changes == Update::None)
		return;
	if(has_flag(changes, Update::Devices)) {
		devices.clear();
		for(const Entry& e : entries)
			if(e.name_size > 0 || e.is_paired)
				devices.push_back(to_device(e));
		ranges::sort(devices, [](const Device& a, const Device& b) {
			if(a.is_connected != b.is_connected)
				return a.is_connected;
			if(a.is_paired != b.is_paired)
				return a.is_paired;
			return a.name < b.name;
		});
	}
	const Update c{changes};
	changes = Update::None;
	if(listener)
		listener(c);
}

// Agent: registered only while a pairing started by connect() runs, and answering only BlueZ about that device.

bool is_pairing_target(sd_bus_message* m) {
	const char* sender{sd_bus_message_get_sender(m)};
	const char* path{};
	if(!sender || owner.data() != string_view{sender} || sd_bus_message_read(m, "o", &path) < 0)
		return false;
	const optional<Address> address{address_of(path)};
	return address && pairing != 0 && pack(string_view{address->data(), address->size()}) == pairing;
}

/// @brief Keeps the call open until answer(); BlueZ takes it back with Cancel after a minute.
int ask_user(sd_bus_message* m, Ask what) {
	drop_question(true);
	question = sd_bus_message_ref(m);
	ask      = what;
	mark(Update::Prompt);
	if(const Entry* const e{find_entry(pairing)})
		news = {.what = Pairing::Asks, .about = *e};
	return 1;
}

int on_request_pin(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	return is_pairing_target(m) ? ask_user(m, Ask::EnterPin) : reject(m);
}

int on_request_passkey(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	return is_pairing_target(m) ? ask_user(m, Ask::EnterPasskey) : reject(m);
}

int on_request_allow(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	return is_pairing_target(m) ? ask_user(m, Ask::Allow) : reject(m);
}

int on_request_confirmation(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	uint32_t passkey{};
	if(!is_pairing_target(m) || sd_bus_message_read(m, "u", &passkey) < 0)
		return reject(m);
	const int r{ask_user(m, Ask::Confirm)};
	format_to_n(code.data(), code.size() - 1, "{:06}", passkey);
	return r;
}

// The user chose this device a moment ago, so what it offers is what they want of it.
int on_authorize_service(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	return is_pairing_target(m) ? sd_bus_reply_method_return(m, "") : reject(m);
}

int show_code(sd_bus_message* m, string_view text, uint16_t arg_typed) {
	const bool is_new{ask != Ask::ShowCode || string_view{code.data()} != text};
	if(is_new) {
		ask_user(m, Ask::ShowCode);
		question = sd_bus_message_unref(question); // this one is answered at once
		ranges::copy(text, code.begin());
	}
	typed = static_cast<uint8_t>(min<size_t>(arg_typed, text.size()));
	mark(Update::Prompt);
	return sd_bus_reply_method_return(m, "");
}

int on_display_pin(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	const char* pin{};
	if(!is_pairing_target(m) || sd_bus_message_read(m, "s", &pin) < 0 || strlen(pin) >= code.size())
		return reject(m);
	return show_code(m, pin, 0);
}

int on_display_passkey(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	uint32_t passkey{};
	uint16_t entered{};
	if(!is_pairing_target(m) || sd_bus_message_read(m, "uq", &passkey, &entered) < 0)
		return reject(m);
	return show_code(m, format("{:06}", passkey), entered);
}

int on_cancel(sd_bus_message* m, void* /*userdata*/, sd_bus_error* /*error*/) {
	const char* const sender{sd_bus_message_get_sender(m)};
	if(!sender || owner.data() != string_view{sender})
		return reject(m);
	drop_question(false);
	return sd_bus_reply_method_return(m, "");
}

constexpr sd_bus_vtable k_agent_vtable[]{
	SD_BUS_VTABLE_START(0),
	SD_BUS_METHOD("Release", "", "", on_cancel, 0),
	SD_BUS_METHOD("RequestPinCode", "o", "s", on_request_pin, SD_BUS_VTABLE_SENSITIVE),
	SD_BUS_METHOD("DisplayPinCode", "os", "", on_display_pin, SD_BUS_VTABLE_SENSITIVE),
	SD_BUS_METHOD("RequestPasskey", "o", "u", on_request_passkey, SD_BUS_VTABLE_SENSITIVE),
	SD_BUS_METHOD("DisplayPasskey", "ouq", "", on_display_passkey, SD_BUS_VTABLE_SENSITIVE),
	SD_BUS_METHOD("RequestConfirmation", "ou", "", on_request_confirmation, SD_BUS_VTABLE_SENSITIVE),
	SD_BUS_METHOD("RequestAuthorization", "o", "", on_request_allow, 0),
	SD_BUS_METHOD("AuthorizeService", "os", "", on_authorize_service, 0),
	SD_BUS_METHOD("Cancel", "", "", on_cancel, 0),
	SD_BUS_VTABLE_END,
};

bool register_agent(uint64_t address) {
	if(agent_slot)
		return false;
	if(sd_bus_add_object_vtable(bus, &agent_slot, k_agent_path, "org.bluez.Agent1", k_agent_vtable, nullptr) < 0)
		return false;
	pairing = address;
	// With a screen and a keyboard BlueZ picks the safest way that the device can take part in.
	if(call("/org/bluez",
		   "org.bluez.AgentManager1",
		   "RegisterAgent",
		   on_action,
		   tag(),
		   0,
		   "os",
		   k_agent_path,
		   "KeyboardDisplay"))
		return true;
	drop_agent(false);
	return false;
}

void set_busy(Entry& e, bool is_busy) {
	assign(e.is_busy, is_busy, Update::Devices);
}

/// @brief Records why it failed, unless the user gave it up.
void report(sd_bus_message* m, string_view what, Entry* e) {
	if(e && exchange(e->is_canceled, false))
		return;
	check_reply(m, what, e);
	if(e && job == pack(e->get_address()))
		news = {.what = Pairing::Failed, .about = *e};
}

void end_job(const Entry* e) {
	if(!e || job == pack(e->get_address()))
		job = 0;
}

int on_connected(sd_bus_message* m, void* userdata, sd_bus_error* /*error*/) {
	if(!is_current(userdata))
		return 0;
	Entry* const        entry{find_entry(userdata)};
	const sd_bus_error* e{sd_bus_message_get_error(m)};
	if(entry)
		set_busy(*entry, false);
	if(e && !sd_bus_error_has_names(e, "org.bluez.Error.AlreadyConnected", "org.bluez.Error.InProgress"))
		report(m, "connecting", entry);
	end_job(entry);
	return 0;
}

bool send_connect(const Entry& e) {
	const Path path{device_path(e)};
	return call(path.data(),
		k_device_iface,
		"Connect",
		on_connected,
		tag(pack(e.get_address())),
		k_connect_timeout_us,
		"");
}

int on_paired(sd_bus_message* m, void* userdata, sd_bus_error* /*error*/) {
	if(!is_current(userdata))
		return 0;
	drop_agent(true);
	Entry* const        entry{find_entry(userdata)};
	const sd_bus_error* e{sd_bus_message_get_error(m)};
	if(e && !sd_bus_error_has_name(e, "org.bluez.Error.AlreadyExists")) {
		if(entry)
			set_busy(*entry, false);
		report(m, "pairing", entry);
		end_job(entry);
		return 0;
	}
	if(!entry || entry->is_canceled) {
		if(entry)
			set_busy(*entry, entry->is_canceled = false);
		end_job(entry);
		return 0;
	}
	// Trusted lets the device connect back on its own later.
	const Path path{device_path(*entry)};
	set_property(path.data(), k_device_iface, "Trusted", true, on_action, tag());
	if(!send_connect(*entry)) {
		set_busy(*entry, false);
		fail(Error::Failed, entry);
		end_job(entry);
	}
	return 0;
}

int on_disconnected(sd_bus_message* m, void* userdata, sd_bus_error* /*error*/) {
	if(!is_current(userdata))
		return 0;
	Entry* const        entry{find_entry(userdata)};
	const sd_bus_error* e{sd_bus_message_get_error(m)};
	if(entry)
		set_busy(*entry, false);
	if(e && !sd_bus_error_has_name(e, "org.bluez.Error.NotConnected"))
		check_reply(m, "disconnecting", entry);
	return 0;
}

int on_scan(sd_bus_message* m, void* userdata, sd_bus_error* /*error*/) {
	const sd_bus_error* e{sd_bus_message_get_error(m)};
	if(!is_current(userdata) || !e || sd_bus_error_has_name(e, "org.bluez.Error.InProgress"))
		return 0;
	stop_scan(false);
	check_reply(m, "scanning");
	return 0;
}

void on_scan_timeout() {
	if(!bus)
		return;
	stop_scan(true);
	notify();
}

int on_power(sd_bus_message* m, void* userdata, sd_bus_error* /*error*/);

bool send_power(bool is_enabled) {
	const bool is_sent{set_property(adapter.data(), k_adapter_iface, "Powered", is_enabled, on_power, tag(is_enabled ? 1 : 0))};
	assign(wanted_power, is_sent && is_enabled != is_powered ? optional{is_enabled} : nullopt, Update::State);
	return is_sent;
}

void on_power_retry() {
	if(!bus || adapter[0] == '\0' || send_power(true))
		return;
	fail(Error::Failed);
	notify();
}

int on_power(sd_bus_message* m, void* userdata, sd_bus_error* /*error*/) {
	const sd_bus_error* e{sd_bus_message_get_error(m)};
	if(!is_current(userdata) || !e)
		return 0;
	// BlueZ learns about a lifted rfkill block a moment after the kernel does.
	if(sd_bus_error_has_name(e, "org.bluez.Error.Blocked") && (reinterpret_cast<uintptr_t>(userdata) & 1) &&
		has_power_retry) {
		has_power_retry = false;
		Timer::cancel(power_timer);
		power_timer = Timer::push(k_power_retry_delay, on_power_retry, 0);
		return 0;
	}
	assign(wanted_power, optional<bool>{}, Update::State);
	check_reply(m, "switching power");
	return 0;
}

// Lifts a soft block on every Bluetooth radio; returns false if a hardware switch holds one.
bool unblock_rfkill() {
	const int fd{open("/dev/rfkill", O_RDWR | O_CLOEXEC | O_NONBLOCK)};
	if(fd < 0) {
		Log::logger(Log::LogLevel::Warning, "Bluetooth: opening /dev/rfkill failed: {}", strerror(errno));
		return true;
	}
	bool         is_hard_blocked{};
	rfkill_event event{};
	while(read(fd, &event, sizeof(event)) >= static_cast<ssize_t>(RFKILL_EVENT_SIZE_V1))
		if(event.type == RFKILL_TYPE_BLUETOOTH && event.hard)
			is_hard_blocked = true;
	event = {.idx = 0, .type = RFKILL_TYPE_BLUETOOTH, .op = RFKILL_OP_CHANGE_ALL, .soft = 0, .hard = 0};
	if(!is_hard_blocked && write(fd, &event, RFKILL_EVENT_SIZE_V1) < 0)
		Log::logger(Log::LogLevel::Warning, "Bluetooth: lifting the rfkill block failed: {}", strerror(errno));
	close(fd);
	return !is_hard_blocked;
}

// Starts an action: returns the device, or nullptr after recording why there is none.
Entry* begin(string_view address) {
	if(!bus)
		return nullptr;
	error         = Error::None;
	error_address = {};
	Entry* const e{find_entry(address)};
	if(!e) {
		fail(Error::NotFound);
		notify();
	}
	return e && !e->is_busy ? e : nullptr;
}

void tell_news() {
	if(const optional<News> n{exchange(news, nullopt)}; n && pairing_listener)
		pairing_listener(n->what, to_device(n->about));
}

void finish() {
	if(bus)
		notify();
}

/// @brief Frees everything. What start() asked for stays, so that a lost bus is looked for again.
void close() {
	Timer::cancel(scan_timer);
	Timer::cancel(power_timer);
	drop_agent(false);
	drop_matches();
	bus = sd_bus_flush_close_unref(bus);
	clear_state();
	set_owner(nullptr);
	error         = Error::None;
	error_address = {};
	changes = Update::None;
	release(entries);
	release(devices);
	Utils::trim_heap();
}

void open() {
	int r{sd_bus_open_system(&bus)};
	if(r >= 0)
		sd_bus_set_description(bus, "angland-bluetooth");
	if(r >= 0 && !subscribe())
		r = -EIO;
	if(r >= 0)
		r = DBus::get_owner_async(bus, k_service, on_probe, nullptr);
	if(r >= 0)
		r = sd_bus_flush(bus);
	if(r < 0) {
		Log::logger(Log::LogLevel::Warning, "Bluetooth: connecting to the system bus failed: {}", strerror(-r));
		close();
		Timer::cancel(retry_timer);
		retry_timer = Timer::push(retry_delay, open, 0.f);
		retry_delay = min(2 * retry_delay, chrono::seconds{k_last_retry});
		return;
	}
	mark(Update::State);
}

}

void start() {
	if(exchange(is_wanted, true) || bus) // a pairing may still have it open
		return;
	retry_delay = k_first_retry;
	open();
}

void stop() {
	is_wanted = false;
	Timer::cancel(retry_timer);
	if(job == 0) {
		close();
		return;
	}
	stop_scan(true); // process() closes it once the pairing has ended
	notify();
}

bool is_active() {
	return is_wanted;
}

pollfd get_poll_fd() {
	return DBus::get_poll_fd(bus);
}

optional<chrono::steady_clock::time_point> get_next_deadline() {
	return DBus::get_deadline(bus);
}

void process() {
	if(!bus)
		return;
	int r{};
	while((r = sd_bus_process(bus, nullptr)) > 0) {
	}
	if(r < 0) {
		Log::logger(Log::LogLevel::Warning, "Bluetooth: bus failed: {}", strerror(-r));
		close();
		Timer::cancel(retry_timer);
		if(is_wanted)
			retry_timer = Timer::push(retry_delay, open, 0.f);
		if(listener)
			listener(Update::State | Update::Devices | Update::Prompt);
		tell_news();
		return;
	}
	notify();
	if(!is_wanted && job == 0)
		close();
	tell_news();
}

void set_pairing_listener(void (*l)(Pairing, const Device&)) {
	pairing_listener = l;
}

void set_listener(void (*l)(Update)) {
	listener = l;
}

State get_state() {
	Status status{Status::Unavailable};
	if(bus && has_owner && adapter[0] != '\0')
		status = is_powered ? Status::On : Status::Off;
	return {
		.status       = status,
		.is_scanning  = is_scanning,
		.is_switching = wanted_power.has_value(),
		.is_loading   = bus && !has_loaded,
		.has_service  = has_owner,
	};
}

span<const Device> get_devices() {
	return devices;
}

Error get_error() {
	return error;
}

string_view get_error_address() {
	return error_address[0] ? string_view{error_address.data(), error_address.size()} : string_view{};
}

Prompt get_prompt() {
	const Entry* const e{ask == Ask::None ? nullptr : find_entry(pairing)};
	if(!e)
		return {};
	return {.ask = ask, .name = e->get_name(), .code = code.data(), .typed = typed};
}

bool answer(string_view text) {
	if(!question)
		return false;
	int r{};
	if(ask == Ask::EnterPin) {
		array<char, 17> pin{};
		if(text.empty() || text.size() >= pin.size())
			return false;
		ranges::copy(text, pin.begin());
		r = sd_bus_reply_method_return(question, "s", pin.data());
		explicit_bzero(pin.data(), pin.size());
	} else if(ask == Ask::EnterPasskey) {
		uint32_t passkey{};
		const auto [end, e]{from_chars(text.data(), text.data() + text.size(), passkey)};
		if(e != errc{} || end != text.data() + text.size() || text.size() > 6)
			return false;
		r = sd_bus_reply_method_return(question, "u", passkey);
	} else {
		r = sd_bus_reply_method_return(question, "");
	}
	if(r < 0)
		Log::logger(Log::LogLevel::Warning, "Bluetooth: answering failed: {}", strerror(-r));
	drop_question(false);
	sd_bus_flush(bus);
	finish();
	return true;
}

void set_enabled(bool is_enabled) {
	if(!bus || adapter[0] == '\0' || wanted_power)
		return;
	error         = Error::None;
	error_address = {};
	if(is_enabled && is_blocked && !unblock_rfkill())
		fail(Error::Blocked);
	else {
		has_power_retry = is_enabled;
		if(!send_power(is_enabled))
			fail(Error::Failed);
	}
	finish();
}

void refresh() {
	if(get_state().status != Status::On)
		return;
	error         = Error::None;
	error_address = {};
	Timer::cancel(scan_timer);
	scan_timer = Timer::push(k_scan_duration, on_scan_timeout, 0);
	if(!is_scanning) {
		is_scanning = true;
		mark(Update::State);
		if(!call(adapter.data(), k_adapter_iface, "StartDiscovery", on_scan, tag(), 0, "")) {
			stop_scan(false);
			fail(Error::Failed);
		}
	}
	finish();
}

void connect(string_view address) {
	Entry* const e{begin(address)};
	if(!e)
		return;
	if(e->is_connected) {
		finish();
		return;
	}
	bool is_sent{};
	if(e->is_paired)
		is_sent = send_connect(*e);
	else if(agent_slot) { // one at a time, as there is one question at a time
		fail(Error::Busy, e);
		finish();
		return;
	} else if(const uint64_t key{pack(address)}; register_agent(key)) {
		// Discovery slows pairing down and is no longer needed.
		stop_scan(true);
		const Path path{device_path(*e)};
		is_sent = call(path.data(), k_device_iface, "Pair", on_paired, tag(key), k_pair_timeout_us, "");
		if(is_sent)
			job = key;
		else
			drop_agent(true);
	}
	e->is_canceled = false;
	if(is_sent)
		set_busy(*e, true);
	else
		fail(Error::Failed, e);
	finish();
}

void cancel(string_view address) {
	Entry* const e{bus ? find_entry(address) : nullptr};
	if(!e || !e->is_busy || e->is_connected)
		return;
	const Path path{device_path(*e)};
	e->is_canceled = true;
	if(pairing == pack(address)) {
		drop_question(true);
		call(path.data(), k_device_iface, "CancelPairing", nullptr, nullptr, 0, "");
	} else {
		call(path.data(), k_device_iface, "Disconnect", nullptr, nullptr, 0, "");
	}
	finish();
}

void disconnect(string_view address) {
	Entry* const e{begin(address)};
	if(!e)
		return;
	const Path path{device_path(*e)};
	if(call(path.data(), k_device_iface, "Disconnect", on_disconnected, tag(pack(address)), 0, ""))
		set_busy(*e, true);
	else
		fail(Error::Failed, e);
	finish();
}

void forget(string_view address) {
	Entry* const e{begin(address)};
	if(!e)
		return;
	const Path path{device_path(*e)};
	if(!call(adapter.data(), k_adapter_iface, "RemoveDevice", on_action, tag(), 0, "o", path.data()))
		fail(Error::Failed);
	finish();
}

}
