#pragma once

#include <memory>
#include <string>
#include <vector>

#include "backend/sysinfo/processes.hpp"
#include "graphics/image.hpp"

// Follows what the computer is doing, only while somebody looks at it.
namespace ActivityMonitor {

/// @brief Reads now, again shortly after, and then every two seconds; `listener` runs for each.
void start(void (*listener)());

/// @brief Stops reading and forgets everything.
void stop();

[[nodiscard]] const SysInfo::Activity& get_activity();

/// @brief Returns a program's name for people, and its icon or nullptr.
struct Look {
	std::string                          name_{};
	std::shared_ptr<const Image::Pixels> icon_{};
};
[[nodiscard]] const Look& get_look(const std::string& program);

/// @brief Shows memory in MB and GB, or in percent, here and in Glance, and saves that.
void set_memory_in_bytes(bool is_in_bytes);

/// @brief Returns the fd the main loop has to watch, or -1.
[[nodiscard]] int get_fd();

/// @brief Takes over finished work.
void process();

}
