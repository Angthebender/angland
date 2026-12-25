#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <poll.h>
#include <sys/types.h>

#include "backend/plugins/manifest.hpp"

namespace Plugin {

/// @brief Runs one plugin as a process of its own. Nothing it does reaches further than its text: one that hangs is ended,
/// one that crashes is tried again ever more seldom, and one that prints without end is read four times a second at most.
class Runner {
public:
	using Clock = std::chrono::steady_clock;

	/// @brief A run that is to end by itself, but takes longer than `time_limit`, is ended.
	explicit Runner(Manifest manifest, Clock::duration time_limit = std::chrono::seconds{10});
	~Runner();
	Runner(const Runner&)            = delete;
	Runner& operator=(const Runner&) = delete;

	[[nodiscard]] const Manifest& get_manifest() const { return manifest_; }
	[[nodiscard]] const Reading&  get_reading() const { return reading_; }

	/// @brief Returns true once it failed too often to be tried again.
	[[nodiscard]] bool is_given_up() const { return is_given_up_; }

	void append_poll_fds(std::vector<pollfd>& out) const;

	/// @brief Returns when process() has something to do without any fd being ready.
	[[nodiscard]] std::optional<Clock::time_point> get_deadline() const;

	/// @brief Does what is due; returns true if the reading changed. While it may not start, no new run begins.
	bool process(Clock::time_point now, bool may_start);

private:
	Manifest          manifest_{};
	Clock::duration   time_limit_{};
	Reading           reading_{};
	std::string       buffer_{};
	pid_t             pid_{-1};
	int               pid_fd_{-1};
	int               output_{-1};
	Clock::time_point started_{};
	Clock::time_point next_run_{};
	Clock::time_point next_read_{};
	int               failures_{};
	bool              is_given_up_{};
	bool              was_killed_{};

	void start(Clock::time_point now);
	void read_output(bool is_last);
	void finish(Clock::time_point now);
	void fail(Clock::time_point now);
};

/// @brief Starts a program in a folder and leaves it alone. Returns its pidfd, readable when it has ended, or -1.
[[nodiscard]] int launch(const std::vector<std::string>& arguments, const std::filesystem::path& folder);

/// @brief Clears away a program of launch() that has ended, and closes the fd.
void clear_away(int pid_fd);

}
