#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <poll.h>

#include "backend/devices/identify.hpp"
#include "backend/devices/tracker.hpp"

// What the sources tell and what they are told. All of them only wait for events.
namespace Devices::Detail {

/// @brief What a source knows about a device.
struct Sighting {
	std::string            id_{};
	Bus                    bus_{};
	Traits                 traits_{};
	std::string            group_{};
	std::optional<uint8_t> battery_{};
};

/// @brief A device is there; a silent one was already there when the source started.
void on_added(Sighting sighting, bool is_silent);

/// @brief More is known about a device that is there.
void on_updated(Sighting sighting);

void on_removed(std::string_view id);

/// @brief The source stopped, or its service did; the device may well be there.
void on_forgotten(std::string_view id);

void on_battery(std::string_view id, uint8_t percent);

/// @brief A device this computer knows, connected or not, so that its icon can be chosen.
void on_known(const Traits& traits);

}

// Bluetooth devices from BlueZ, battery levels from BlueZ and UPower: one connection to the system bus.
namespace Devices::SystemBus {

void init();
void shutdown();

/// @brief Returns the fd to watch and what for; -1 without a bus.
[[nodiscard]] pollfd get_poll_fd();

void process();

/// @brief Asks UPower for the levels it has; answers arrive through on_battery().
void look_up_batteries();

}

// USB devices from udev, by way of libsystemd.
namespace Devices::Usb {

/// @brief A device as udev describes it.
struct Entry {
	Detail::Sighting sighting_{};
	bool             is_skipped_{}; // a hub, a radio, a part of the computer
};

/// @brief Lists what is plugged in. Reads files, so not for the frame loop; needs no init().
[[nodiscard]] std::vector<Entry> list();

/// @brief Starts listening. Events wait in the socket until process() is called.
void init();
void shutdown();
[[nodiscard]] int get_fd();

/// @brief Takes over list(), silently.
void set_present(std::vector<Entry> entries);

void process();

}

// The headphone jack, from PipeWire.
namespace Devices::Jack {

void init();
void shutdown();

}
