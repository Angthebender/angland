#include "app/modes.hpp"

#include <algorithm>
#include <chrono>

#include "app/API.hpp"
#include "backend/sysinfo/chime.hpp"
#include "backend/timer.hpp"
#include "backend/wayland.hpp"

using namespace std;
using namespace std::chrono;

namespace {

constexpr auto  k_step{milliseconds{33}};
constexpr float k_step_share{33.f / 900.f}; // the fade takes 0.9 s

bool               is_silent_on{};
bool               is_night_on{};
float              progress{}; // 0 neutral, 1 warm
Timer::EventHandle next_step{};

void step() {
	next_step = {};
	const float target{is_night_on ? 1.f : 0.f};
	progress = is_night_on ? min(progress + k_step_share, target) : max(progress - k_step_share, target);
	Wayland::set_warmth(progress * progress * (3.f - 2.f * progress));
	if(progress != target)
		next_step = Api::push_event(duration_cast<microseconds>(k_step), step, 0.f);
}

}

namespace Modes {

bool is_silent() {
	return is_silent_on;
}

void set_silent(bool is_on) {
	is_silent_on = is_on;
	if(is_on)
		SysInfo::Chime::stop(); // a timer that rings right now keeps its alert, without the sound
}

bool has_night() {
	return Wayland::can_set_warmth();
}

bool is_night() {
	return is_night_on;
}

void set_night(bool is_on) {
	if(is_on == is_night_on || !has_night())
		return;
	is_night_on = is_on;
	if(!Timer::is_pending(next_step))
		step();
}

}
