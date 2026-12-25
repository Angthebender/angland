#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// Which workspaces have something new: an app there sent a notification, or a window asks to be looked at. Visiting the
// workspace answers it. Known on Hyprland only.
namespace Attention {

/// @brief Starts listening to the compositor; `listener` runs whenever a workspace joins or leaves.
void init(void (*listener)());

void shutdown();

[[nodiscard]] bool is_wanted(int32_t workspace);

/// @brief Marks the workspace of an app's window, unless the user is there.
void add_app(std::string app_id, std::string app_name);

/// @brief Brings an app's window forward, on whichever workspace it is.
void focus_app(std::string app_id, std::string app_name);

/// @brief Returns the fd the main loop has to watch, or -1.
[[nodiscard]] int get_fd();

/// @brief Takes over finished work.
void process();

}
