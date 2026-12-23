#include "backend/privacy/privacy.hpp"

#include <algorithm>
#include <chrono>
#include <optional>
#include <utility>

#include "backend/privacy/detect.hpp"
#include "backend/privacy/source.hpp"
#include "backend/timer.hpp"

using namespace std;
using namespace std::chrono;

namespace {

using Privacy::Detail::Debounce;

// Streams start and stop in several steps, and some apps only try a device; neither may flash a sign.
constexpr auto k_show_delay{300ms};
constexpr auto k_hide_delay{200ms};

const Debounce k_stream{k_show_delay, k_hide_delay};
const Debounce k_at_once{0ms, 0ms};

Debounce camera_stream{k_stream};
Debounce camera_file{k_at_once}; // the scan has waited already
Debounce mic{k_stream};
Debounce mute{k_at_once};

Privacy::State     state{};
Privacy::Listener  listener{};
Timer::EventHandle timer{};
bool               is_running{};

void arm();

void commit() {
	timer = {};
	const auto now{steady_clock::now()};
	for(Debounce* const flag : {&camera_stream, &camera_file, &mic, &mute})
		flag->commit(now);
	const Privacy::State next{
		.is_camera_on_ = camera_stream.get() || camera_file.get(),
		.is_mic_on_    = mic.get(),
		.is_mic_muted_ = mute.get(),
	};
	arm();
	if(exchange(state, next) != next && listener)
		listener(state);
}

void arm() {
	Timer::cancel(timer);
	timer = {};
	optional<Debounce::Clock::time_point> next{};
	for(const Debounce* const flag : {&camera_stream, &camera_file, &mic, &mute})
		if(const auto deadline{flag->get_deadline()})
			next = next ? min(*next, *deadline) : *deadline;
	if(next)
		timer = Timer::push(duration_cast<microseconds>(*next - steady_clock::now()), commit, 0.f);
}

}

namespace Privacy {

namespace Detail {

void request_update() {
	if(!is_running)
		return;
	const auto now{steady_clock::now()};
	camera_stream.feed(Pipewire::is_camera_in_use(), now);
	camera_file.feed(Camera::is_held(), now);
	mic.feed(Pipewire::is_mic_in_use(), now);
	mute.feed(Pipewire::is_mic_muted(), now);
	arm();
}

}

void init(Paths paths) {
	if(is_running)
		return;
	is_running = true;
	Camera::init(std::move(paths));
	Pipewire::init();
}

void shutdown() {
	is_running = false;
	Pipewire::shutdown();
	Camera::shutdown();
	Timer::cancel(timer);
	timer         = {};
	camera_stream = mic = k_stream;
	camera_file = mute = k_at_once;
	state              = {};
}

int get_fd() {
	return Camera::get_fd();
}

void process() {
	Camera::process();
}

State get_state() {
	return state;
}

void set_listener(Listener arg_listener) {
	listener = arg_listener;
}

void toggle_mic_mute() {
	Pipewire::toggle_mute();
}

}
