#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>

#include "app/clock_math.hpp"

// The countdown and the stopwatch themselves, without anything to look at. They go on while no page shows them, and
// while the computer sleeps. The process only wakes when the countdown ends, or for the changes a viewer asked for.
namespace ClockTools {

enum class Phase : uint8_t {
	Idle,
	Running,
	Paused,
	Ringing, // over, and nobody has answered yet
};

/// @brief What a listener is told about.
enum class Change : uint8_t {
	Tick,  // only the time went on
	State, // something started, stopped, was reset or ended
};

/// @brief Places that show the time. The ball beside the pill needs its seconds; the pages also the moving end of the ring or the
/// hundredths, at most 30 times per second.
enum class Viewer : uint8_t {
	Ball,
	TimerPage,
	StopwatchPage,
};

/// @brief One lap: its number, counted from 1, and its length.
struct Lap {
	size_t              number_{};
	ClockMath::Duration time_{};
};

/// @brief Laps kept; older ones are dropped.
inline constexpr size_t k_kept_laps{3};

/// @brief Registers what to run after a change.
void init(void (*on_change)(Change));

/// @brief Returns the fd to poll, or -1 while neither was ever used.
[[nodiscard]] int get_fd();

/// @brief Handles the readable fd.
void process();

/// @brief Forgets everything and closes the fd.
void shutdown();

/// @brief Says whether `viewer` is on screen; tells about the time right away when it appears.
void set_watching(Viewer viewer, bool is_watching);

/// @brief Starts a countdown in place of the one before.
void start_countdown(std::chrono::seconds length);

/// @brief Pauses a running countdown or goes on with a paused one.
void toggle_countdown();

/// @brief Ends a countdown early, or answers it when it is ringing.
void stop_countdown();

[[nodiscard]] Phase get_countdown_phase();

/// @brief Returns the length last started.
[[nodiscard]] std::chrono::seconds get_countdown_length();

[[nodiscard]] ClockMath::Duration get_countdown_left();

/// @brief Starts the stopwatch or goes on with it.
void start_stopwatch();

void pause_stopwatch();

/// @brief Sets the stopwatch to zero and forgets its laps.
void reset_stopwatch();

/// @brief Ends a lap; does nothing unless the stopwatch runs.
void add_lap();

/// @brief Returns Idle at zero, else Running or Paused.
[[nodiscard]] Phase get_stopwatch_phase();

[[nodiscard]] ClockMath::Duration get_stopwatch_time();

/// @brief Returns the last laps, newest first; valid until the next change.
[[nodiscard]] std::span<const Lap> get_laps();

}
