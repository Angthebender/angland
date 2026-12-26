#pragma once

#include <cstdint>
#include <optional>

#include <pipewire/pipewire.h>

#include "backend/sysinfo/sysinfo.hpp"

namespace SysInfo::Detail {

/// @brief Source kind packed into epoll event data.
enum class Tag : uint8_t {
	Pipewire,
	Backlight,
	Power,
	PowerPoll,
};

/// @brief Registers fd with the epoll instance for events; returns true on success.
bool watch(int fd, Tag tag, uint32_t events);

/// @brief Removes fd from the epoll instance.
void unwatch(int fd);

}

namespace SysInfo::Pipewire {

/// @brief Initializes PipeWire and schedules reconnects.
void init();

/// @brief Tears down PipeWire.
void shutdown();

/// @brief Processes pending PipeWire events; returns true if volume changed.
bool dispatch();

/// @brief Returns the loop that PipeWire objects must live on, or nullptr if unavailable.
pw_loop* get_loop();

/// @brief Function told about a new connection, and with nullptr that it is about to go.
using CoreListener = void (*)(pw_core*);

/// @brief Shares the connection with another module; the listener hears of the current one at once.
void add_core_listener(CoreListener listener);

/// @brief Stops telling a listener.
void remove_core_listener(CoreListener listener);

/// @brief Returns current volume, or nullopt if unavailable.
std::optional<Volume> get_volume();

/// @brief Sets the default sink's volume, binding its device on first use.
void set_volume(float level);

/// @brief Returns true once after the devices or the defaults changed.
bool take_device_change();

/// @brief Returns the outputs and microphones.
std::vector<AudioDevice> get_audio_devices();

/// @brief Makes a device the default one of its kind.
void set_default_audio_device(uint32_t id);

/// @brief Mutes or unmutes the default sink.
void set_muted(bool is_muted);

/// @brief Unbinds the device bound by set_volume().
void release_control();

}

namespace SysInfo::Backlight {

/// @brief Finds a backlight device and watches its brightness.
void init();

/// @brief Stops watching the backlight device.
void shutdown();

/// @brief Re-reads brightness after a notification; returns true if it changed.
bool dispatch();

/// @brief Returns current brightness 0..1, or nullopt if unavailable.
std::optional<float> get_brightness();

/// @brief Sets the brightness through logind, connecting to it on first use.
void set_brightness(float level);

/// @brief Uses `apply` in place of a backlight, if there is none.
void set_dimmer(void (*apply)(float level));

/// @brief Closes the connection opened by set_brightness().
void release_control();

}

namespace SysInfo::Supply {

/// @brief Starts watching power state: UPower if available, otherwise sysfs uevents plus a poll timer.
void init();

/// @brief Stops watching power state.
void shutdown();

/// @brief Drains pending power events; returns true if power state changed.
bool dispatch();

/// @brief Re-reads sysfs on the fallback poll timer; returns true if power state changed.
bool poll();

/// @brief Returns current power state, or nullopt if unavailable.
std::optional<Power> get_power();

}

#ifdef ANGLAND_HAS_UPOWER
namespace SysInfo::Upower {

/// @brief Connects to UPower on the system bus; returns false if it is unavailable.
bool init();

/// @brief Drops the UPower connection.
void shutdown();

/// @brief Returns true while connected to UPower.
bool is_active();

/// @brief Processes pending UPower signals; returns true if power state changed or the connection was lost.
bool dispatch();

/// @brief Returns current power state, or nullopt if not connected.
std::optional<Power> get_power();

}
#endif
