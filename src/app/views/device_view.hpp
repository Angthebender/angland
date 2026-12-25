#pragma once

#include <cstdint>

#include "scene/context.hpp"
#include "utils/struct.hpp"

// The pill opens for a moment when a device connects or disconnects: its icon, its name and its battery. It listens to
// Devices for the whole session and switches the island into StateType::Device on its own.
namespace DeviceView {

inline constexpr float k_height{56.f};
inline constexpr float k_radius{k_height / 2.f};

/// @brief Font handles used by the alert.
struct Fonts {
	FontHandle title_{};
	FontHandle body_{};
	FontHandle caption_{};
};

/// @brief Starts watching for devices.
void init(Object::Context& ctx, const Fonts& fonts);

/// @brief Follows the settings.
void apply_config();

void shutdown();

/// @brief Builds the current alert on the given background.
void start(Object::Handle bg);

/// @brief Stops its timer and destroys its nodes.
void stop();

/// @brief Tells it that the pill is free again, for the alerts that had to wait.
void on_rest();

/// @brief Returns the width of the current alert in pixels.
[[nodiscard]] uint32_t get_width();

/// @brief Returns true if the current alert is about a Bluetooth device.
[[nodiscard]] bool is_bluetooth();

}
