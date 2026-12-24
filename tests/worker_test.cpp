#include <chrono>
#include <print>
#include <source_location>
#include <stop_token>
#include <string_view>
#include <thread>
#include <vector>

#include <poll.h>

#include "utils/worker.hpp"

using namespace std;
using namespace std::chrono;

namespace {

int failures{};

void check(bool is_true, string_view what, source_location at = source_location::current()) {
	if(is_true)
		return;
	++failures;
	println(stderr, "{}:{}: {}", at.file_name(), at.line(), what);
}

#define CHECK(...) check((__VA_ARGS__), #__VA_ARGS__)

/// @brief Finishes jobs as the main loop does until `count` of them have been.
void wait_for(Utils::Worker& worker, const vector<int>& done, size_t count) {
	const auto end{steady_clock::now() + 10s};
	while(done.size() < count && steady_clock::now() < end) {
		pollfd fd{.fd = worker.get_fd(), .events = POLLIN, .revents = 0};
		if(poll(&fd, 1, 100) > 0)
			worker.process();
	}
}

}

int main() {
	Utils::Worker worker{};
	CHECK(worker.get_fd() == -1);

	const auto  here{this_thread::get_id()};
	vector<int> done{};
	const auto  job{[&](int i) {
		return [&done, i, here](const stop_token&) -> Utils::Worker::Finish {
			const bool is_away{this_thread::get_id() != here};
			return [&done, i, here, is_away] {
				CHECK(is_away && this_thread::get_id() == here);
				done.push_back(i);
			};
		};
	}};

	for(int i{}; i < 500; ++i)
		worker.post(job(i));
	wait_for(worker, done, 500);
	CHECK(done.size() == 500);
	for(int i{}; i < static_cast<int>(done.size()); ++i)
		CHECK(done[static_cast<size_t>(i)] == i);

	// Around the moment when the thread gives up waiting, no job may be lost.
	for(const auto pause : {1990ms, 1999ms, 2000ms, 2001ms, 2010ms}) {
		done.clear();
		this_thread::sleep_for(pause);
		worker.post(job(1));
		wait_for(worker, done, 1);
		CHECK(done.size() == 1);
	}

	// Stopping does not wait for a long job, nor for the ones behind it.
	done.clear();
	worker.post([](const stop_token& stop) -> Utils::Worker::Finish {
		while(!stop.stop_requested())
			this_thread::sleep_for(1ms);
		return {};
	});
	worker.post(job(2));
	this_thread::sleep_for(20ms);
	const auto begin{steady_clock::now()};
	worker.stop();
	CHECK(steady_clock::now() - begin < 500ms);
	CHECK(done.empty() && worker.get_fd() == -1);

	// And it can start again.
	worker.post(job(3));
	wait_for(worker, done, 1);
	CHECK(done.size() == 1);

	if(failures == 0)
		println("ok");
	return failures == 0 ? 0 : 1;
}
