#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "backend/devices/identify.hpp"

// Decides which connections deserve an alert. One physical device gets one, however often it registers; a cable that
// slips and a controller that starts over get none.
namespace Devices {

enum class Bus : uint8_t {
	Usb,
	Bluetooth,
	Jack,
	Fake, // from `angland device`
};

struct Device {
	std::string            id_{}; // unique among what is connected: a sysfs path, a D-Bus path
	Bus                    bus_{};
	std::string            key_{}; // Identity::key_
	std::string            name_{};
	Kind                   kind_{Kind::Other};
	std::string            group_{}; // devices of one group that arrive together are one: the hub inside a headset
	std::optional<uint8_t> battery_{};
};

struct Alert {
	Device      device_{};
	bool        is_connected_{};
	std::string note_{}; // said in place of the state
};

class Tracker {
public:
	using Clock = std::chrono::steady_clock;

	/// @brief A device is there. A silent one was there before anyone looked and gets no alert.
	void add(Device device, Clock::time_point now, bool is_silent);

	/// @brief More is known about a device: its kind, its name.
	void update(const Device& device);

	/// @brief A device has gone.
	void remove(std::string_view id, Clock::time_point now);

	/// @brief Drops a device without an alert, for when the source stopped rather than the device.
	void forget(std::string_view id);

	/// @brief Notes a battery level; returns true if the device is known and it is new.
	bool set_battery(std::string_view id, uint8_t percent);

	/// @brief Returns the alerts that are due.
	[[nodiscard]] std::vector<Alert> take(Clock::time_point now);

	/// @brief Returns when take() has something to do.
	[[nodiscard]] std::optional<Clock::time_point> get_deadline() const;

	/// @brief Returns a device that is connected; nullptr if it is not.
	[[nodiscard]] const Device* find(std::string_view id) const;

private:
	enum class State : uint8_t {
		Arriving,
		Present,
		Leaving,
	};

	struct Entry {
		Device            device_{};
		State             state_{};
		Clock::time_point deadline_{}; // not while Present
		Clock::time_point since_{};
		std::string       twin_{}; // the same device on another bus, which speaks for both
	};

	std::vector<Entry> entries_{};

	Entry* get(std::string_view id);
	void   erase(std::string_view id);
};

}
