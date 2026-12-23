#pragma once

#include <deque>
#include <functional>
#include <mutex>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

#include <sys/eventfd.h>
#include <unistd.h>

#include "utils/memory.hpp"

namespace Utils {

/// @brief Runs slow work away from the frame loop, one job after the other. The thread exists only while there is some.
class Worker {
public:
	/// @brief Finishes a job on the thread that calls process().
	using Finish = std::move_only_function<void()>;
	/// @brief Work for the other thread; it should give up when the token says so.
	using Job = std::move_only_function<Finish(const std::stop_token&)>;

	Worker()                         = default;
	Worker(const Worker&)            = delete;
	Worker& operator=(const Worker&) = delete;

	~Worker() { stop(); }

	/// @brief Returns the fd that is readable when jobs are done, or -1 before the first one.
	[[nodiscard]] int get_fd() const { return fd_; }

	/// @brief Queues a job.
	void post(Job job) {
		if(fd_ == -1)
			fd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
		{
			const std::scoped_lock lock{mutex_};
			jobs_.push_back(std::move(job));
			if(std::exchange(is_running_, true))
				return;
		}
		// Joins the last thread, which has nothing left to do but to end.
		thread_ = std::jthread{[this](const std::stop_token& token) { run(token); }};
	}

	/// @brief Finishes what is done.
	void process() {
		eventfd_t count{};
		static_cast<void>(eventfd_read(fd_, &count));
		std::vector<Finish> done{};
		{
			const std::scoped_lock lock{mutex_};
			done.swap(done_);
		}
		for(Finish& finish : done)
			if(finish)
				finish();
	}

	/// @brief Drops what is left and waits for the job that runs.
	void stop() {
		{
			const std::scoped_lock lock{mutex_};
			jobs_.clear();
		}
		thread_ = {};
		done_.clear();
		if(fd_ != -1)
			close(std::exchange(fd_, -1));
	}

private:
	std::mutex          mutex_{};
	std::deque<Job>     jobs_{};
	std::vector<Finish> done_{};
	bool                is_running_{};
	int                 fd_{-1};
	std::jthread        thread_{};

	void run(const std::stop_token& token) {
		while(true) {
			Job job{};
			{
				const std::scoped_lock lock{mutex_};
				if(jobs_.empty() || token.stop_requested()) {
					is_running_ = false;
					break;
				}
				job = std::move(jobs_.front());
				jobs_.pop_front();
			}
			Finish finish{job(token)};
			job = {}; // whatever it held is gone before anyone hears of the result
			const std::scoped_lock lock{mutex_};
			done_.push_back(std::move(finish));
			static_cast<void>(eventfd_write(fd_, 1));
		}
		trim_heap();
	}
};

}
