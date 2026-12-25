#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "backend/sysinfo/usage.hpp"

// What runs on this computer and what it costs. Reading it takes some milliseconds, so it belongs on a worker thread.
namespace SysInfo {

/// @brief One running process, safe against its number being given to another one later.
struct Process {
	int      pid_{};
	uint64_t started_{}; // in ticks since the computer started
};

/// @brief All processes of one program, as "firefox" with its forty.
struct Program {
	std::string          name_{};
	float                cpu_{};    // share of the whole computer, 0 to 100
	uint64_t             memory_{}; // bytes that it does not share
	std::vector<Process> processes_{};
	bool                 can_quit_{}; // belongs to the user, and the session does not depend on it
};

/// @brief Everything at one moment.
struct Activity {
	std::optional<float>  cpu_{}; // unknown in the first one: it takes two to compare
	Usage::Memory         memory_{};
	std::vector<Program>  programs_{};
};

/// @brief Reads the activity since the last call. Belongs to one thread at a time.
class ActivityReader {
public:
	[[nodiscard]] Activity read();

private:
	struct Known {
		uint64_t    started_{};
		uint64_t    ticks_{};
		std::string name_{};
		bool        is_seen_{};
		bool        is_own_{};
	};

	std::unordered_map<int, Known> known_{};
	Usage::Times                   last_{};
};

/// @brief Asks every process of a program to end, as closing it would. One that is gone meanwhile is left out.
void quit(const Program& program);

/// @brief Returns the numbers of a line of /proc/PID/stat, or nullopt if it is broken. The name in it may hold anything.
struct Stat {
	std::string_view name_{};
	int              parent_{};
	uint64_t         ticks_{};
	uint64_t         started_{};
};
[[nodiscard]] std::optional<Stat> parse_stat(std::string_view line);

/// @brief Returns what a program is called: its file, or for an interpreter the script it runs. `arguments` are separated by
/// zero bytes, as in /proc/PID/cmdline.
[[nodiscard]] std::string name_program(std::string_view file, std::string_view arguments, std::string_view fallback);

/// @brief Returns true if ending this program would take the desktop with it.
[[nodiscard]] bool is_essential(std::string_view name);

}
