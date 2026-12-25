#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include <poll.h>

namespace Wifi {

/// @brief Bitmask of what changed in a single notification.
enum class Update : uint8_t {
	None     = 0,
	State    = 1, // status, radio switch, scanning, or the current network and its strength
	Networks = 2, // visible networks, their strength, or the saved profiles
	Error    = 4, // an action failed; see get_error()
};

/// @brief Combines update flags.
[[nodiscard]] constexpr Update operator|(Update a, Update b) {
	return static_cast<Update>(std::to_underlying(a) | std::to_underlying(b));
}

/// @brief Returns true if flag u is set in set.
[[nodiscard]] constexpr bool has_flag(Update set, Update u) {
	return (std::to_underlying(set) & std::to_underlying(u)) != 0;
}

/// @brief Connection status of the Wi-Fi device.
enum class Status : uint8_t {
	Unavailable, // stopped, neither NetworkManager nor iwd is running, or there is no Wi-Fi device
	Off,         // radio switched off, in software or by a hardware switch
	Disconnected,
	Connecting,
	Connected,
};

/// @brief What a network asks for before it lets a device in.
enum class Security : uint8_t {
	Open, // including Enhanced Open (OWE)
	Wep,
	Personal,   // WPA, WPA2 or WPA3 with a password
	Enterprise, // 802.1X
};

/// @brief Why the last action failed.
enum class Error : uint8_t {
	None,
	Denied,        // polkit refused the action
	WrongPassword, // missing, malformed, or rejected by the network
	WrongLogin,    // an 802.1X network refused the login, or its certificate is not one we can check
	NotFound,      // the network is out of range
	Unsupported,   // WEP networks, and with iwd 802.1X ones, can only be joined through a saved profile
	Failed,
};

/// @brief State of the Wi-Fi device.
struct State {
	Status           status{};
	bool             is_scanning{};
	std::string_view ssid;       // the network being joined or joined; empty otherwise
	uint8_t          strength{}; // 0 to 100, of that network
	bool             needs_sign_in{}; // joined, but a web page has to let us through first
	bool             is_loading{};    // nothing is known yet; the rest only says so
	bool             has_service{};   // NetworkManager or iwd runs
	bool             is_blocked{};    // off by a hardware switch, which only a hand can turn back
};

/// @brief What a network is joined with. Only an Enterprise network has a user.
struct Login {
	std::string_view user;
	std::string_view password;
	bool             should_verify{true}; // the network has to prove who it is before it gets the password
};

/// @brief A visible network; access points sharing an SSID are merged into the strongest one.
struct Network {
	std::string_view ssid;
	uint8_t          strength{}; // 0 to 100
	Security         security{};
	bool             is_saved{};
	bool             is_active{}; // being joined or joined
};

/// @brief Connects to the system bus and loads the Wi-Fi state from NetworkManager, or from iwd when only iwd
/// runs. Does nothing if already started. Follows the daemons as they start and stop, staying started with
/// Status::Unavailable while neither runs.
void start();

/// @brief Closes the bus connection and frees every resource of this module. An attempt to join goes on until it ends, so that a
/// profile that does not work is not left behind.
void stop();

/// @brief Returns true between start and stop.
[[nodiscard]] bool is_active();

/// @brief Returns what to poll the bus for; its descriptor is -1 while stopped.
[[nodiscard]] pollfd get_poll_fd();

/// @brief Returns when process() has to run even if nothing arrives.
[[nodiscard]] std::optional<std::chrono::steady_clock::time_point> get_next_deadline();

/// @brief Reads pending bus messages, ends calls that nobody answered, and notifies the listener of changes.
void process();

/// @brief Registers the listener invoked with what changed.
void set_listener(void (*listener)(Update));

/// @brief Returns the device state. Its view stays valid until the next process() or stop().
[[nodiscard]] State get_state();

/// @brief Returns visible networks, the active one first, then by strength. Views stay valid until the next
/// process() or stop().
[[nodiscard]] std::span<const Network> get_networks();

/// @brief Returns the SSIDs of saved Wi-Fi profiles, sorted, in range or not. Views stay valid until the next
/// process() or stop().
[[nodiscard]] std::span<const std::string_view> get_saved();

/// @brief Returns the domain whose servers may ask for a password: for "me@login.college.edu" it is "college.edu". Empty without one.
[[nodiscard]] std::string_view get_login_domain(std::string_view user);

/// @brief Returns why the last action failed, until the next action is requested.
[[nodiscard]] Error get_error();

/// @brief Switches the Wi-Fi radio on or off; returns false if the request could not be sent.
bool set_enabled(bool is_enabled);

/// @brief Asks the device to scan; returns false if the request could not be sent.
bool scan();

/// @brief Joins a visible network, or a saved one when the password is empty. A new profile is kept only once it
/// connects, and only then replaces the saved ones. Returns false, with get_error() set, if the
/// request could not be sent; later failures arrive as Update::Error.
bool connect(std::string_view ssid, const Login& login = {});

/// @brief Disconnects the device, or gives up joining. The daemon will not auto-connect again until the next connect().
bool disconnect();

/// @brief Deletes every saved profile for ssid; returns false if there is none.
bool forget(std::string_view ssid);

}
