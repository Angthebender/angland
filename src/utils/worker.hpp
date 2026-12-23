#pragma once

#include <chrono>
#include <condition_variable>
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

/// @brief Runs slow work away from the frame loop, one job after the other. The thread exists only while there is some,
/// and two seconds longer.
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
			if(std::exchange(is_running_, true)) {
				wake_.notify_one();
				return;
			}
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
	// Jobs tend to follow each other: what one finds is what the next works on.
	static constexpr std::chrono::seconds k_linger{2};

	std::mutex                  mutex_{};
	std::condition_variable_any wake_{};
	std::deque<Job>             jobs_{};
	std::vector<Finish>         done_{};
	bool                        is_running_{};
	int                         fd_{-1};
	std::jthread                thread_{};

	/// @brief Waits for the next job; false after a while without one.
	bool take(const std::stop_token& token, Job& job) {
		std::unique_lock lock{mutex_};
		wake_.wait_for(lock, token, k_linger, [this] { return !jobs_.empty(); });
		if(jobs_.empty() || token.stop_requested())
			return false;
		job = std::move(jobs_.front());
		jobs_.pop_front();
		return true;
	}

	/// @brief Says that the thread is about to end, unless a job came at the last moment.
	bool leave(const std::stop_token& token) {
		const std::scoped_lock lock{mutex_};
		if(!jobs_.empty() && !token.stop_requested())
			return false;
		is_running_ = false;
		return true;
	}

	void run(const std::stop_token& token) {
		do {
			for(Job job{}; take(token, job);) {
				Finish finish{job(token)};
				job = {}; // whatever it held is gone before anyone hears of the result
				const std::scoped_lock lock{mutex_};
				done_.push_back(std::move(finish));
				static_cast<void>(eventfd_write(fd_, 1));
			}
			trim_heap(); // before leave(): post() waits for a thread that has left
		} while(!leave(token));
	}
};

}
