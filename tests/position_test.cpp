#include <cstdlib>
#include <print>
#include <source_location>

#include "lyricsmpris/detail/mpris.hpp"

using namespace std;
using namespace std::chrono;
using namespace LyricsMpris;
using namespace LyricsMpris::Detail;

namespace {

int failures{};

void check(bool is_ok, source_location where = source_location::current()) {
	if(is_ok)
		return;
	++failures;
	println(stderr, "{}:{}: failed", where.file_name(), where.line());
}

const Clock::time_point k_start{Clock::now()};

struct Song {
	State   state_{};
	Reading reading_{};

	explicit Song(Playback playback) {
		state_.playback_   = playback;
		state_.sampled_at_ = k_start;
		reading_.since_    = k_start;
	}

	void report(Milliseconds value, Milliseconds at) { take_position(state_, reading_, value, k_start + at); }

	[[nodiscard]] Milliseconds at(Milliseconds t) const { return estimated_position(state_, k_start + t); }
};

void test_exact_player() {
	Song s{Playback::Playing};
	s.report(41234ms, 0ms);
	check(s.at(500ms) == 41734ms);
	s.report(42300ms, 1000ms); // it knows better than the estimate
	check(s.at(1000ms) == 42300ms);
	check(s.state_.has_position_);
}

void test_whole_seconds() {
	Song s{Playback::Playing};
	s.report(41000ms, 0ms);
	s.report(41000ms, 900ms);
	check(s.at(900ms) == 41900ms); // agrees, so the time does not go back
	s.report(43000ms, 1500ms);     // the estimate was behind
	check(s.at(1500ms) == 43000ms);
	s.report(10000ms, 2500ms);     // moved without telling
	check(s.at(2500ms) == 10000ms);
}

void test_no_position() {
	Song s{Playback::Playing};
	s.report(0ms, 0ms);
	check(s.state_.has_position_);
	s.report(0ms, 1000ms);
	check(s.state_.has_position_); // may still be loading
	s.report(0ms, 2000ms);
	check(!s.state_.has_position_);
	s.report(1000ms, 3000ms);
	check(s.state_.has_position_);
}

void test_paused() {
	Song s{Playback::Paused};
	s.report(0ms, 0ms);
	s.report(0ms, 60000ms);
	check(s.state_.has_position_);
	check(s.at(60000ms) == 0ms);
	s.report(-5ms, 61000ms);
	check(s.at(61000ms) == 0ms);
}

}

int main() {
	test_exact_player();
	test_whole_seconds();
	test_no_position();
	test_paused();
	if(failures)
		println(stderr, "{} failed", failures);
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
