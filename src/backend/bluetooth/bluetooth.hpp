#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include <poll.h>

namespace Bluetooth {

/// @brief Bitmask of what changed in a single notification.
enum class Update : uint8_t {
	None    = 0,
	State   = 1, // status or discovery
	Devices = 2, // the device list or any device's properties
	Error   = 4, // an action failed; see get_error()
	Prompt  = 8, // a pairing asks something, or no longer does; see get_prompt()
};

/// @brief Combines update flags.
[[nodiscard]] constexpr Update operator|(Update a, Update b) {
	return static_cast<Update>(std::to_underlying(a) | std::to_underlying(b));
}

/// @brief Returns true if flag u is set in set.
[[nodiscard]] constexpr bool has_flag(Update set, Update u) {
	return (std::to_underlying(set) & std::to_underlying(u)) != 0;
}

/// @brief Power status of the adapter.
enum class Status : uint8_t {
	Unavailable, // stopped, BlueZ is not running, or there is no adapter
	Off,         // powered off, or blocked by rfkill
	On,
};

/// @brief What a device is, from the icon name BlueZ derives from its class.
enum class Kind : uint8_t {
	Other,
	Headphones, // including headsets
	Speaker,
	Keyboard,
	Mouse, // including tablets
	Gamepad,
	Phone,
	Computer,
};

/// @brief Why the last action failed.
enum class Error : uint8_t {
	None,
	Denied,     // polkit refused the action
	Blocked,    // a hardware switch keeps the adapter off
	AuthFailed, // the device refused to pair, or nobody answered in time
	NotFound,   // the device is gone or out of range
	Busy,       // another device is being paired
	Failed,
};

/// @brief State of the adapter.
struct State {
	Status status{};
	bool   is_scanning{};  // a refresh() is running
	bool   is_switching{}; // it is on its way to the other one of On and Off
	bool   is_loading{};   // nothing is known yet; the rest only says so
	bool   has_service{};  // BlueZ runs
};

/// @brief What a pairing asks the user.
enum class Ask : uint8_t {
	None,
	Confirm,      // whether the device shows the same code
	Allow,        // whether to pair at all; the device has no code to compare
	ShowCode,     // to type the code on the device
	EnterPin,     // for the PIN of an old device, 1 to 16 characters
	EnterPasskey, // for the up to six digits that the device shows
};

/// @brief The question of the running pairing. Codes are never logged and are wiped once answered.
struct Prompt {
	Ask              ask{};
	std::string_view name{}; // of the device
	std::string_view code{}; // for Confirm and ShowCode
	uint8_t          typed{}; // how much of the code was typed on the device so far, for ShowCode
};

/// @brief News of a pairing for whoever is not looking at the list.
enum class Pairing : uint8_t {
	Asks,
	Failed,
};

/// @brief A device BlueZ knows about, paired or seen in the last scans.
struct Device {
	std::string_view name;
	std::string_view address; // "AA:BB:CC:DD:EE:FF"; identifies the device in actions
	Kind             kind{};
	int8_t           battery{-1}; // 0 to 100, or -1 if the device does not report it
	bool             is_paired{};
	bool             is_connected{};
	bool             is_busy{}; // a connect(), disconnect() or pairing of it is running
};

/// @brief Connects to the system bus and loads the adapter and its devices from BlueZ. Does nothing if already
/// started. Stays started with Status::Unavailable while BlueZ is not running, and picks it up when it appears.
void start();

/// @brief Closes the bus connection and releases every resource. A pairing that runs is brought to its end first. Safe
/// to call when not started.
void stop();

/// @brief Returns true between start() and stop().
[[nodiscard]] bool is_active();

/// @brief Returns what to poll the bus for; its descriptor is -1 if not started.
[[nodiscard]] pollfd get_poll_fd();

/// @brief Returns when process() has to run even if nothing arrives.
[[nodiscard]] std::optional<std::chrono::steady_clock::time_point> get_next_deadline();

/// @brief Handles pending bus traffic, then calls the listener once if anything changed.
void process();

/// @brief Sets the function called after process() with what changed; nullptr removes it.
void set_listener(void (*listener)(Update));

/// @brief Sets the function told about a pairing even after stop(); `device` is valid during the call.
void set_pairing_listener(void (*listener)(Pairing what, const Device& device));

/// @brief Returns the adapter state.
[[nodiscard]] State get_state();

/// @brief Returns the devices, connected first, then paired, then by name. Valid until the next process().
[[nodiscard]] std::span<const Device> get_devices();

/// @brief Returns why the last action failed; cleared when the next action starts.
[[nodiscard]] Error get_error();

/// @brief Returns the address of the device that error is about; empty if it is about none.
[[nodiscard]] std::string_view get_error_address();

/// @brief Returns what the running pairing asks. Valid until the next process() or answer().
[[nodiscard]] Prompt get_prompt();

/// @brief Answers it; `text` is what was typed for EnterPin and EnterPasskey. Returns false if that cannot be a code.
bool answer(std::string_view text = {});

/// @brief Powers the adapter on or off, lifting a soft rfkill block when powering on.
void set_enabled(bool is_enabled);

/// @brief Looks for nearby devices for a few seconds; calling it again during a scan restarts the countdown.
void refresh();

/// @brief Connects to a device, pairing and trusting it first if it is not paired yet.
void connect(std::string_view address);

/// @brief Disconnects a device.
void disconnect(std::string_view address);

/// @brief Gives up a connect() or pairing that runs.
void cancel(std::string_view address);

/// @brief Removes a device and its pairing.
void forget(std::string_view address);

}
