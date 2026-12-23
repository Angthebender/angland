#pragma once

#include <array>
#include <cstddef>

#include "backend/privacy/privacy.hpp"

// What the two sources and the module tell each other.

namespace Privacy::Detail {

/// @brief Called by a source, also from inside PipeWire callbacks, when what it reports may have changed.
void request_update();

}

namespace Privacy::Pipewire {

/// @brief Follows SysInfo's PipeWire connection through its reconnects.
void init();

/// @brief Drops everything held on the connection.
void shutdown();

/// @brief Returns true if an app records from a microphone.
[[nodiscard]] bool is_mic_in_use();

/// @brief Returns true if the default microphone is muted.
[[nodiscard]] bool is_mic_muted();

/// @brief Returns true if PipeWire streams from a camera.
[[nodiscard]] bool is_camera_in_use();

/// @brief Mutes or unmutes the default microphone.
void toggle_mute();

}

namespace Privacy::Camera {

/// @brief Watches the video devices.
void init(Paths paths);

/// @brief Stops the scan thread and the watches.
void shutdown();

/// @brief Returns the epoll fd, or -1.
[[nodiscard]] int get_fd();

/// @brief Handles pending events and a finished scan.
void process();

/// @brief Returns true if a process other than PipeWire holds a camera open.
[[nodiscard]] bool is_held();

}
