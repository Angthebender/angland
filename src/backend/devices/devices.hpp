#pragma once

#include <chrono>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <poll.h>

#include "backend/devices/identify.hpp"
#include "backend/devices/tracker.hpp"

// Watches Bluetooth, USB and the headphone jack, and tells when a device has come or gone. It only waits for events;
// what is there when it starts is not news.
namespace Devices {

/// @brief The mapping file, among the resources and, for the user's own lines, next to the config.
inline constexpr std::string_view k_file_name{"devices.txt"};

struct Options {
	bool                        is_on_{};
	std::map<std::string, Kind> icons_{}; // the user's choice, by Identity::key_
	std::vector<std::string>    files_{}; // paths of devices.txt; an earlier one wins
};

struct Listeners {
	void (*on_alert_)(const Alert& alert){};
	void (*on_battery_)(std::string_view id, uint8_t percent){};
};

/// @brief Starts watching, if the options say so. SysInfo has to run already: the jack shares its connection.
void init(const Listeners& listeners, Options options);

/// @brief Takes over new options and reads the files again.
void apply(Options options);

void shutdown();

/// @brief Pretends that a device connects, for looking at an icon without owning the device. It takes the way of a real
/// one, except that no source has seen it. Works while the alerts are off, too.
void fake_connect(Kind kind, std::string_view name, std::optional<uint8_t> battery);

/// @brief Pretends that it disconnects.
void fake_disconnect(Kind kind, std::string_view name);

/// @brief Adds the fds the main loop has to watch.
void append_poll_fds(std::vector<pollfd>& out);

/// @brief Returns when process() has to run even if no fd is ready.
[[nodiscard]] std::optional<std::chrono::steady_clock::time_point> get_next_deadline();

void process(std::span<const pollfd> ready);

}
