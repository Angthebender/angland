#include "utils/run_program.hpp"

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace std;
using namespace std::chrono;

namespace {
constexpr size_t  k_max_answer{size_t{64} * 1024};
constexpr seconds k_patience{5};
}

namespace Utils {

optional<string> run_program(vector<string> words, const stop_token& token) {
	array<int, 2> pipe_fds{-1, -1};
	if(pipe2(pipe_fds.data(), O_CLOEXEC) == -1)
		return {};
	posix_spawn_file_actions_t files{};
	posix_spawn_file_actions_init(&files);
	posix_spawn_file_actions_adddup2(&files, pipe_fds[1], STDOUT_FILENO);
	posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
	posix_spawnattr_t attributes{};
	posix_spawnattr_init(&attributes);
	sigset_t none{};
	sigemptyset(&none);
	posix_spawnattr_setsigmask(&attributes, &none);
	posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK);
	vector<char*> arguments{};
	for(string& word : words)
		arguments.push_back(word.data());
	arguments.push_back(nullptr);
	pid_t     child{};
	const int error{posix_spawn(&child, words.front().c_str(), &files, &attributes, arguments.data(), environ)};
	posix_spawnattr_destroy(&attributes);
	posix_spawn_file_actions_destroy(&files);
	::close(pipe_fds[1]);
	if(error != 0) {
		::close(pipe_fds[0]);
		return {};
	}

	string                answer{};
	bool                  is_done{};
	const auto            deadline{steady_clock::now() + k_patience};
	array<char, 4096>     buffer{};
	while(!is_done && !token.stop_requested() && steady_clock::now() < deadline && answer.size() < k_max_answer) {
		pollfd ready{.fd = pipe_fds[0], .events = POLLIN, .revents = 0};
		if(poll(&ready, 1, 100) <= 0)
			continue;
		const ssize_t n{read(pipe_fds[0], buffer.data(), buffer.size())};
		if(n > 0)
			answer.append(buffer.data(), static_cast<size_t>(n));
		else if(n == 0 || errno != EINTR)
			is_done = true;
	}
	::close(pipe_fds[0]);
	if(!is_done)
		kill(child, SIGTERM);
	int state{};
	while(waitpid(child, &state, 0) == -1 && errno == EINTR) {
	}
	return is_done && WIFEXITED(state) && WEXITSTATUS(state) == 0 ? optional{std::move(answer)} : nullopt;
}

}
