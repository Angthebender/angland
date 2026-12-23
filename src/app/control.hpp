#pragma once

#include <string_view>

// Lets a key binding or a script drive the running island: `angland hide`, `angland music`, ...
// One datagram per command on a private socket in XDG_RUNTIME_DIR, one island per Wayland display.
namespace Control {

/// @brief Sends `command` to the running island; returns the process exit code.
[[nodiscard]] int send(std::string_view command);

/// @brief Opens the socket; returns false if another island already answers on this display.
[[nodiscard]] bool init();

/// @brief Returns the fd to poll, or -1.
[[nodiscard]] int get_fd();

/// @brief Runs the commands that arrived.
void process();

/// @brief Closes and removes the socket.
void shutdown();

}
