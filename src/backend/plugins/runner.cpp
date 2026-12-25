#include "backend/plugins/runner.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <utility>

#include <fcntl.h>
#include <spawn.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include "utils/log.hpp"

using namespace std;
using namespace std::chrono;

namespace {

constexpr auto k_between_reads{250ms};
constexpr auto k_healthy{60s};     // after this long an end is no failure of the start
constexpr auto k_max_pause{300s};
constexpr int  k_max_failures{6};

/// @brief Starts a program with nothing open but its output, in a session of its own. Returns 0 or an errno value.
int spawn(const vector<string>& arguments, const string& folder, int output, pid_t& pid) {
	vector<char*> argv{};
	for(const string& a : arguments)
		argv.push_back(const_cast<char*>(a.c_str())); // posix_spawn does not write to them
	argv.push_back(nullptr);

	posix_spawn_file_actions_t files{};
	posix_spawn_file_actions_init(&files);
	posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
	if(output == -1)
		posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
	else
		posix_spawn_file_actions_adddup2(&files, output, STDOUT_FILENO);
	posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
	posix_spawn_file_actions_addclosefrom_np(&files, STDERR_FILENO + 1);
	posix_spawn_file_actions_addchdir_np(&files, folder.c_str());

	posix_spawnattr_t attributes{};
	posix_spawnattr_init(&attributes);
	// The island blocks the signals it reads through its signalfd; a child would keep them blocked.
	sigset_t none{};
	sigemptyset(&none);
	posix_spawnattr_setsigmask(&attributes, &none);
	sigset_t usual{};
	sigemptyset(&usual);
	sigaddset(&usual, SIGPIPE);
	posix_spawnattr_setsigdefault(&attributes, &usual);
	posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSID);
	const int error{posix_spawnp(&pid, argv[0], &files, &attributes, argv.data(), environ)};
	posix_spawnattr_destroy(&attributes);
	posix_spawn_file_actions_destroy(&files);
	return error;
}

int open_pid(pid_t pid) {
	return static_cast<int>(syscall(SYS_pidfd_open, pid, 0));
}

void close_fd(int& fd) {
	if(fd != -1)
		close(exchange(fd, -1));
}

}

namespace Plugin {

Runner::Runner(Manifest manifest, Clock::duration time_limit) : manifest_{std::move(manifest)}, time_limit_{time_limit} {
	if(manifest_.run_.empty())
		reading_.is_shown_ = true; // only a button
	next_run_ = Clock::now();
}

Runner::~Runner() {
	if(pid_ != -1) {
		kill(-pid_, SIGKILL);
		waitpid(pid_, nullptr, 0);
	}
	close_fd(pid_fd_);
	close_fd(output_);
}

void Runner::append_poll_fds(vector<pollfd>& out) const {
	if(pid_fd_ != -1)
		out.push_back({.fd = pid_fd_, .events = POLLIN, .revents = 0});
	if(output_ != -1 && Clock::now() >= next_read_)
		out.push_back({.fd = output_, .events = POLLIN, .revents = 0});
}

optional<Runner::Clock::time_point> Runner::get_deadline() const {
	if(manifest_.run_.empty() || is_given_up_)
		return nullopt;
	if(pid_ == -1)
		return next_run_;
	optional<Clock::time_point> out{};
	if(manifest_.every_ > 0 && !was_killed_)
		out = started_ + time_limit_;
	if(output_ != -1 && next_read_ > Clock::now())
		out = out ? min(*out, next_read_) : next_read_;
	return out;
}

bool Runner::process(Clock::time_point now, bool may_start) {
	if(manifest_.run_.empty() || is_given_up_)
		return false;
	const Reading before{reading_};
	if(pid_ == -1) {
		if(may_start && now >= next_run_)
			start(now);
		return reading_ != before;
	}
	if(output_ != -1 && now >= next_read_)
		read_output(false);
	siginfo_t info{};
	if(waitid(P_PID, static_cast<id_t>(pid_), &info, WEXITED | WNOHANG | WNOWAIT) == 0 && info.si_pid == pid_)
		finish(now);
	else if(manifest_.every_ > 0 && !was_killed_ && now >= started_ + time_limit_) {
		was_killed_ = true;
		kill(-pid_, SIGKILL);
	}
	return reading_ != before;
}

void Runner::start(Clock::time_point now) {
	array<int, 2> ends{-1, -1};
	if(pipe2(ends.data(), O_CLOEXEC) != 0) {
		fail(now);
		return;
	}
	started_       = now;
	was_killed_    = false;
	const int error{spawn(manifest_.run_, manifest_.folder_.string(), ends[1], pid_)};
	close(ends[1]);
	if(error != 0) {
		pid_ = -1;
		close(ends[0]);
		Log::logger(Log::LogLevel::Warning, "Plugins: {} does not start: {}", manifest_.id_, strerror(error));
		fail(now);
		return;
	}
	pid_fd_    = open_pid(pid_);
	output_    = ends[0];
	next_read_ = {};
	buffer_.clear();
	fcntl(output_, F_SETFL, O_NONBLOCK);
}

void Runner::read_output(bool is_last) {
	// The newest whole line counts. More than this at once can wait: the pipe fills up and the plugin with it.
	array<char, 4096> chunk{};
	const ssize_t     size{::read(output_, chunk.data(), chunk.size())};
	if(size == 0 || (size < 0 && errno != EAGAIN && errno != EINTR))
		close_fd(output_);
	if(size > 0) {
		buffer_.append(chunk.data(), static_cast<size_t>(size));
		next_read_ = Clock::now() + k_between_reads;
	}
	if(is_last && !buffer_.empty() && !buffer_.ends_with('\n'))
		buffer_ += '\n';
	if(const size_t end{buffer_.rfind('\n')}; end != string::npos) {
		const string_view lines{string_view{buffer_}.substr(0, end)};
		reading_ = parse_line(lines.substr(lines.rfind('\n') + 1).substr(0, k_max_line));
		buffer_.erase(0, end + 1);
	}
	if(buffer_.size() > k_max_line)
		buffer_.clear();
}

void Runner::finish(Clock::time_point now) {
	// What it left running would hold the pipe open.
	kill(-pid_, SIGKILL);
	int status{};
	waitpid(exchange(pid_, -1), &status, 0);
	close_fd(pid_fd_);
	if(output_ != -1)
		read_output(true);
	close_fd(output_);
	const bool has_worked{WIFEXITED(status) && WEXITSTATUS(status) == 0 && !was_killed_};
	if(manifest_.every_ > 0 && has_worked) {
		failures_ = 0;
		next_run_ = max(now, started_ + seconds{manifest_.every_});
	} else {
		if(manifest_.every_ == 0 && now - started_ > k_healthy)
			failures_ = 0;
		fail(now);
	}
}

void Runner::fail(Clock::time_point now) {
	reading_ = {};
	if(++failures_ >= k_max_failures) {
		is_given_up_ = true;
		Log::logger(Log::LogLevel::Warning, "Plugins: {} failed {} times and is left alone now", manifest_.id_, failures_);
		return;
	}
	const auto pause{min<Clock::duration>(seconds{1 << failures_}, k_max_pause)};
	next_run_ = now + max<Clock::duration>(pause, seconds{manifest_.every_});
}

int launch(const vector<string>& arguments, const filesystem::path& folder) {
	if(arguments.empty() || arguments[0].empty())
		return -1;
	pid_t pid{-1};
	if(const int error{spawn(arguments, folder.string(), -1, pid)}; error != 0) {
		Log::logger(Log::LogLevel::Warning, "Plugins: {} does not start: {}", arguments[0], strerror(error));
		return -1;
	}
	return open_pid(pid);
}

void clear_away(int pid_fd) {
	siginfo_t info{};
	waitid(P_PIDFD, static_cast<id_t>(pid_fd), &info, WEXITED | WNOHANG);
	close(pid_fd);
}

}
