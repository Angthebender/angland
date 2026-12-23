#pragma once

#include <string>

// Tells whether apps use the camera or the microphone, and whether the microphone is muted.
namespace Privacy {

/// @brief What is in use right now.
struct State {
	bool is_camera_on_{};
	bool is_mic_on_{};
	bool is_mic_muted_{}; // the default microphone; false without one
	/// @brief Compares all fields.
	bool operator==(const State&) const = default;
};

/// @brief Where the kernel's files are; tests point these at a directory of their own.
struct Paths {
	std::string dev_{"/dev"};
	std::string proc_{"/proc"};
	std::string udev_{"/run/udev/data"};
	std::string video_class_{"/sys/class/video4linux"};
};

/// @brief Starts watching; needs Timer and SysInfo to be initialized.
void init(Paths paths = {});

/// @brief Stops watching; call before SysInfo::shutdown().
void shutdown();

/// @brief Returns the fd to poll for camera events, or -1. PipeWire events arrive through SysInfo's.
[[nodiscard]] int get_fd();

/// @brief Handles pending camera events.
void process();

/// @brief Returns the current state.
[[nodiscard]] State get_state();

/// @brief Function told about a changed state.
using Listener = void (*)(const State&);

/// @brief Sets the function called after each change, or nullptr for none; it never runs inside a PipeWire callback.
void set_listener(Listener listener);

/// @brief Mutes or unmutes the default microphone; no-op without one.
void toggle_mic_mute();

}
