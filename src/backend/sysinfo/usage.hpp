#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace SysInfo::Usage {

/// @brief Processor time since the start, in ticks of all cores together.
struct Times {
	uint64_t total_{};
	uint64_t idle_{};
};

/// @brief Memory in bytes; "used" is what programs could not get.
struct Memory {
	uint64_t used_{};
	uint64_t total_{};
};

/// @brief Reads /proc/stat; zeros if that fails. Safe on any thread, as is read_memory().
[[nodiscard]] Times read_times();

/// @brief Reads /proc/meminfo; zeros if that fails.
[[nodiscard]] Memory read_memory();

/// @brief Returns bytes as people read them: "412 MB", "14.5 GB".
[[nodiscard]] std::string format_bytes(uint64_t bytes);

/// @brief Opens the proc files and takes a first sample. Does nothing if already started.
void start();

/// @brief Closes the proc files. Values read as nullopt / empty afterward.
void stop();

/// @brief Returns true between a successful start and stop.
[[nodiscard]] bool is_active();

/// @brief Re-reads CPU and memory usage; returns true if either changed. Does nothing while stopped.
bool sample();

// CPU is the busy share since the previous sample, so it stays nullopt until the second one.
/// @brief Returns CPU usage as 0..100, or nullopt while stopped or unavailable.
[[nodiscard]] std::optional<uint8_t> get_cpu();

/// @brief Returns used memory (total - MemAvailable) as 0..100, or nullopt while stopped or unavailable.
[[nodiscard]] std::optional<uint8_t> get_memory();

// The text getters point into static buffers rewritten on the next change; copy them to keep them.
/// @brief Returns the used memory in bytes, or 0 while stopped.
[[nodiscard]] uint64_t get_used_memory();

/// @brief Returns CPU usage as text like "42%", or empty while stopped or unavailable.
[[nodiscard]] std::string_view get_cpu_text();

/// @brief Returns used memory as text like "78%", or empty while stopped or unavailable.
[[nodiscard]] std::string_view get_memory_text();

}
