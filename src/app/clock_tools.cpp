#include "app/clock_tools.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <optional>
#include <utility>
#include <vector>

#include <sys/timerfd.h>
#include <unistd.h>

#include "utils/log.hpp"

using namespace std;
using namespace std::chrono;
using ClockMath::Duration;
using ClockMath::Span;

namespace {

constexpr seconds  k_give_up_after{60};  // an alert nobody answers
constexpr Duration k_frame{1000ms / 30};
constexpr int      k_ring_steps{360};    // moves of a ring's end that can still be told apart

struct Countdown {
	ClockTools::Phase phase_{};
	seconds           length_{};
	Span              span_{};
	Duration          rings_since_{};
};

struct Stopwatch {
	Span                    span_{};
	Duration                laps_total_{}; // where the current lap began
	size_t                  lap_count_{};
	vector<ClockTools::Lap> laps_{};
};

Countdown                  countdown{};
Stopwatch                  stopwatch{};
array<bool, 3>             watching{};
void (*on_change)(ClockTools::Change){};

// A timerfd of its own: the shared one stands still while the computer sleeps.
int                fd{-1};
optional<Duration> armed{};

Duration get_now() {
	timespec now{};
	clock_gettime(CLOCK_BOOTTIME, &now);
	return seconds{now.tv_sec} + nanoseconds{now.tv_nsec};
}

Duration get_left(const Duration now) {
	return max<Duration>(countdown.length_ - countdown.span_.get_elapsed(now), Duration::zero());
}

bool is_countdown_on() {
	return countdown.phase_ == ClockTools::Phase::Running || countdown.phase_ == ClockTools::Phase::Paused;
}

// When something next has to happen, if ever.
optional<Duration> get_next(const Duration now) {
	optional<Duration> next{};
	const auto         by      = [&next](const Duration at) { next = next ? min(*next, at) : at; };
	const auto         is_seen = [](ClockTools::Viewer v) { return watching[to_underlying(v)]; };

	if(countdown.phase_ == ClockTools::Phase::Ringing) {
		by(countdown.rings_since_ + k_give_up_after);
	} else if(countdown.phase_ == ClockTools::Phase::Running) {
		const Duration left{get_left(now)};
		by(now + left);
		if(is_seen(ClockTools::Viewer::Ball) || is_seen(ClockTools::Viewer::TimerPage))
			by(now + ClockMath::get_until_tick_down(left));
		if(is_seen(ClockTools::Viewer::TimerPage))
			by(now + max<Duration>(k_frame, Duration{countdown.length_} / k_ring_steps));
	}
	if(stopwatch.span_.is_running()) {
		if(is_seen(ClockTools::Viewer::StopwatchPage))
			by(now + k_frame);
		// The ball shows the countdown if there are both.
		if(is_seen(ClockTools::Viewer::Ball) && !is_countdown_on())
			by(now + ClockMath::get_until_tick_up(stopwatch.span_.get_elapsed(now)));
	}
	return next;
}

void arm() {
	const auto next{get_next(get_now())};
	if(next == armed)
		return;
	if(fd == -1) {
		fd = timerfd_create(CLOCK_BOOTTIME, TFD_CLOEXEC | TFD_NONBLOCK);
		if(fd == -1) {
			Log::logger(Log::LogLevel::Error, "ClockTools: timerfd_create failed: {}", strerror(errno));
			return;
		}
	}
	itimerspec spec{};
	if(next) {
		const auto whole{floor<seconds>(*next)};
		spec.it_value = {.tv_sec = static_cast<time_t>(whole.count()), .tv_nsec = static_cast<long>((*next - whole).count())};
	}
	if(timerfd_settime(fd, TFD_TIMER_ABSTIME, &spec, nullptr) == -1)
		Log::logger(Log::LogLevel::Error, "ClockTools: timerfd_settime failed: {}", strerror(errno));
	armed = next;
}

void announce(const ClockTools::Change change) {
	arm();
	if(on_change)
		on_change(change);
}

}

namespace ClockTools {

void init(void (*arg_on_change)(Change)) {
	on_change = arg_on_change;
}

int get_fd() {
	return fd;
}

void process() {
	uint64_t expirations{};
	if(read(fd, &expirations, sizeof(expirations)) == -1)
		return; // re-armed since poll saw it
	armed.reset();
	const Duration now{get_now()};
	if(countdown.phase_ == Phase::Running && get_left(now) == Duration::zero()) {
		countdown.phase_       = Phase::Ringing;
		countdown.span_        = {};
		countdown.rings_since_ = now;
		announce(Change::State);
	} else if(countdown.phase_ == Phase::Ringing && now >= countdown.rings_since_ + k_give_up_after) {
		stop_countdown();
	} else {
		announce(Change::Tick);
	}
}

void shutdown() {
	on_change = nullptr;
	countdown = {};
	stopwatch = {};
	watching  = {};
	armed.reset();
	if(fd != -1)
		close(exchange(fd, -1));
}

void set_watching(const Viewer viewer, const bool is_watching) {
	if(exchange(watching[to_underlying(viewer)], is_watching) == is_watching)
		return;
	if(is_watching)
		announce(Change::Tick);
	else
		arm();
}

void start_countdown(const seconds length) {
	countdown = {.phase_ = Phase::Running, .length_ = clamp(length, seconds{1}, ClockMath::k_longest)};
	countdown.span_.start(get_now());
	announce(Change::State);
}

void toggle_countdown() {
	if(countdown.phase_ == Phase::Running) {
		countdown.span_.pause(get_now());
		countdown.phase_ = Phase::Paused;
	} else if(countdown.phase_ == Phase::Paused) {
		countdown.span_.start(get_now());
		countdown.phase_ = Phase::Running;
	} else {
		return;
	}
	announce(Change::State);
}

void stop_countdown() {
	if(countdown.phase_ == Phase::Idle)
		return;
	countdown.phase_ = Phase::Idle;
	countdown.span_  = {};
	announce(Change::State);
}

Phase get_countdown_phase() {
	return countdown.phase_;
}

seconds get_countdown_length() {
	return countdown.length_;
}

Duration get_countdown_left() {
	return get_left(get_now());
}

void start_stopwatch() {
	if(stopwatch.span_.is_running())
		return;
	stopwatch.span_.start(get_now());
	announce(Change::State);
}

void pause_stopwatch() {
	if(!stopwatch.span_.is_running())
		return;
	stopwatch.span_.pause(get_now());
	announce(Change::State);
}

void reset_stopwatch() {
	if(get_stopwatch_phase() == Phase::Idle)
		return;
	stopwatch = {};
	announce(Change::State);
}

void add_lap() {
	if(!stopwatch.span_.is_running())
		return;
	const Duration now{stopwatch.span_.get_elapsed(get_now())};
	if(stopwatch.laps_.size() == k_kept_laps)
		stopwatch.laps_.pop_back();
	stopwatch.laps_.insert(stopwatch.laps_.begin(),
		{.number_ = ++stopwatch.lap_count_, .time_ = now - exchange(stopwatch.laps_total_, now)});
	announce(Change::State);
}

Phase get_stopwatch_phase() {
	if(stopwatch.span_.is_running())
		return Phase::Running;
	return stopwatch.span_.banked_ > Duration::zero() ? Phase::Paused : Phase::Idle;
}

Duration get_stopwatch_time() {
	return stopwatch.span_.get_elapsed(get_now());
}

span<const Lap> get_laps() {
	return stopwatch.laps_;
}

}
