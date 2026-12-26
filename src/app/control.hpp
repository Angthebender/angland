#pragma once

#include <string>
#include <string_view>
#include <vector>

// Lets a key binding or a script drive the running island: `angland hide`, `angland music`, ...
// One datagram per command on a private socket in XDG_RUNTIME_DIR, one island per Wayland display.
namespace Control {

/// @brief Sends `command` to the running island; returns the process exit code.
[[nodiscard]] int send(std::string_view command);

/// @brief Returned by start_in_background() in the process that goes on to be the island.
inline constexpr int k_go_on{-1};

/// @brief Starts the island detached from the terminal; the caller exits with the result unless it is k_go_on.
[[nodiscard]] int start_in_background();

/// @brief Opens the settings window, on `page` if one is named: "calendars".
void open_settings(std::string_view page = {});

/// @brief Hands a web address to the user's browser; anything but a plain https address is ignored.
void open_link(std::string_view link);

/// @brief Starts a program in `folder`, or at home; returns 0 or an errno value. It lives on without the island.
int launch(std::vector<std::string> words, const std::string& folder);

/// @brief Opens the page of a Wi-Fi network that wants a sign-in, in the user's browser.
void open_sign_in();

/// @brief Opens the socket; returns false if another island already answers on this display.
[[nodiscard]] bool init();

/// @brief Returns the fd to poll, or -1.
[[nodiscard]] int get_fd();

/// @brief Runs the commands that arrived.
void process();

/// @brief Closes and removes the socket.
void shutdown();

}
