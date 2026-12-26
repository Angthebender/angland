#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

#include <poll.h>

// Sleep, restart and the like, through systemd-logind. It has a connection only while somebody uses it.
namespace Session {

enum class Action : uint8_t {
	Sleep,
	Hibernate,
	Restart,
	ShutDown,
};

inline constexpr std::size_t k_action_count{4};

/// @brief Asks logind what this computer can do; `on_change` runs when an answer is there.
void start(void (*on_change)());

/// @brief Ends the connection, or lets a request that is under way finish first.
void stop();

/// @brief Returns whether the action can work here; true until logind has said otherwise.
[[nodiscard]] bool can(Action action);

/// @brief Does it. `on_done` hears whether logind agreed; not after stop(). One request at a time.
void run(Action action, void (*on_done)(bool is_ok));

/// @brief Returns what the main loop has to watch.
[[nodiscard]] pollfd get_poll_fd();

/// @brief Returns when process() has to run even if nothing arrives.
[[nodiscard]] std::optional<std::chrono::steady_clock::time_point> get_next_deadline();

/// @brief Takes in what has arrived.
void process();

}
