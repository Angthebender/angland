#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "app/drop_motion.hpp"
#include "utils/liquid.hpp"

using namespace std;
using Liquid::Box;
using Liquid::Pair;
using Liquid::Shape;
using Place = DropMotion::Place;

namespace {

int failures{};

void check(const bool is_good, const char* const what, const float value = 0.f) {
	if(is_good)
		return;
	++failures;
	printf("FAILED: %s (%g)\n", what, static_cast<double>(value));
}

constexpr Shape k_pill{270.f, 10.f, 140.f, 38.f, 19.f};

Shape make_ball(const float gap_below) {
	return {.x_ = 321.f, .y_ = 48.f + gap_below, .width_ = 38.f, .height_ = 38.f, .radius_ = 19.f};
}

void test_blend() {
	check(Liquid::get_blend(0.f, 0.f) == 0.f, "no reach, no blend");
	check(Liquid::get_blend(30.f, 17.f) == 0.f, "no bulge towards something far away");
	for(const float reach : {4.f, 9.f, 11.f, 17.f}) {
		float before{Liquid::get_blend(-20.f, reach)};
		for(float gap{-20.f}; gap < 3.f * reach; gap += .05f) {
			const float blend{Liquid::get_blend(gap, reach)};
			// One shape while the blend is larger than twice the gap.
			check((blend > 2.f * gap) == (gap < reach) || abs(gap - reach) < .06f, "the neck holds up to its reach and snaps there", gap);
			check(abs(blend - before) < .05f * 2.f * reach, "the blend does not jump", gap);
			before = blend;
		}
	}
	// The gaps at rest are out of reach of the shortest neck.
	check(Liquid::get_blend(DropMotion::k_side_gap, 4.f) == 0.f, "a resting ball is round");
	check(Liquid::get_blend(DropMotion::k_below_gap, 4.f) == 0.f, "a resting panel is plain");
}

void test_gap() {
	check(abs(Liquid::get_gap(k_pill, make_ball(5.f)) - 5.f) < 1e-3f, "gap below");
	check(Liquid::get_gap(k_pill, make_ball(-10.f)) < 0.f, "overlap is negative");
	const Shape beside{.x_ = 418.f, .y_ = 10.f, .width_ = 38.f, .height_ = 38.f, .radius_ = 19.f};
	check(abs(Liquid::get_gap(k_pill, beside) - 8.f) < 1e-3f, "gap beside");
}

// The strips the blur region was made of before there were drops.
vector<Box> get_plain_rows(const Shape& s) {
	vector<Box> out{};
	const float r{clamp(s.radius_, 0.f, min(s.width_, s.height_) * .5f)};
	for(int row{static_cast<int>(ceil(s.y_))}; row < static_cast<int>(floor(s.y_ + s.height_)); ++row) {
		float d{};
		if(static_cast<float>(row) < s.y_ + r)
			d = s.y_ + r - static_cast<float>(row);
		else if(static_cast<float>(row + 1) > s.y_ + s.height_ - r)
			d = static_cast<float>(row + 1) - (s.y_ + s.height_ - r);
		const float inset{d > 0.f ? r - sqrt(max(0.f, r * r - d * d)) : 0.f};
		const int   left{static_cast<int>(ceil(s.x_ + inset))};
		const int   right{static_cast<int>(floor(s.x_ + s.width_ - inset))};
		if(right <= left)
			continue;
		if(!out.empty() && out.back()[0] == left && out.back()[2] == right - left)
			++out.back()[3];
		else
			out.push_back({left, row, right - left, 1});
	}
	return out;
}

void test_boxes() {
	vector<Box> boxes{};
	for(const Shape& s : {k_pill, Shape{154.f, 58.f, 372.f, 238.f, 36.f}, Shape{270.f, 10.f, 140.f, 38.f, 0.f}}) {
		Liquid::get_boxes({.first_ = s}, boxes);
		check(boxes == get_plain_rows(s), "one shape has the rows it always had", s.width_);
	}

	// Necks in every direction: the boxes stay inside the outline and leave out less than two pixels at any edge.
	for(const float angle : {0.f, .4f, .9f, 1.2f, 1.57f})
		for(float distance{20.f}; distance < 110.f; distance += 3.7f) {
			const float x{340.f + cos(angle) * distance};
			const float y{29.f + sin(angle) * distance};
			Pair        p{.first_ = k_pill, .second_ = {x - 19.f, y - 19.f, 38.f, 38.f, 19.f}};
			p.blend_ = Liquid::get_blend(Liquid::get_gap(p.first_, p.second_), 17.f);
			Liquid::get_boxes(p, boxes);
			const auto is_covered = [&boxes](const int px, const int py) {
				return ranges::any_of(boxes,
					[px, py](const Box& b) { return px >= b[0] && px < b[0] + b[2] && py >= b[1] && py < b[1] + b[3]; });
			};
			for(int py{}; py < 170; ++py)
				for(int px{250}; px < 480; ++px) {
					const float d{Liquid::get_distance(p, static_cast<float>(px) + .5f, static_cast<float>(py) + .5f)};
					if(is_covered(px, py))
						check(d < 0.f, "no blur outside the outline", d);
					else
						check(d > -2.f, "no hole inside the outline", d);
				}
		}
}

struct Run {
	DropMotion motion_{};
	Shape      pill_{k_pill};
	float      least_gap_{1e6f};
	float      thickest_{};
	int        steps_{};

	void go(const Place place) { motion_.go(place, pill_, 372.f, 238.f, 36.f); }

	void advance(const float seconds) {
		constexpr float k_frame{1.f / 240.f};
		for(float t{}; t < seconds; t += k_frame) {
			const Pair before{motion_.get_pair(pill_)};
			const bool was_out{motion_.is_out()};
			motion_.step(k_frame, pill_);
			++steps_;
			const Pair now{motion_.get_pair(pill_)};
			check(isfinite(now.second_.x_ + now.second_.width_ + now.blend_ + now.first_.height_), "finite");
			check(abs(now.first_.height_ - k_pill.height_) < 3.f, "the pill gives only a little", now.first_.height_);
			check(now.first_.x_ == pill_.x_ && now.first_.width_ == pill_.width_, "the pill never moves sideways");
			if(was_out && motion_.is_out()) {
				const float moved{abs(now.second_.x_ + now.second_.width_ * .5f - before.second_.x_ - before.second_.width_ * .5f)};
				check(moved < 12.f, "no jump", moved);
				check(abs(now.blend_ - before.blend_) < 14.f, "no sudden neck", now.blend_ - before.blend_);
				least_gap_ = min(least_gap_, Liquid::get_gap(now.first_, now.second_));
			}
			if(was_out && !motion_.is_out())
				for(float x{pill_.x_ - 5.f}; x < pill_.x_ + pill_.width_ + 5.f; x += 1.f)
					for(float y{pill_.y_ - 5.f}; y < pill_.y_ + pill_.height_ + 5.f; y += 1.f)
						check(abs(Liquid::get_distance(before, x, y) - Liquid::get_distance(before.first_, x, y)) < .3f ||
							Liquid::get_distance(before.first_, x, y) < -.5f, "it leaves without a trace",
							Liquid::get_distance(before, x, y) - Liquid::get_distance(before.first_, x, y));
		}
	}

	void check_rest(const char* const what) {
		check(!motion_.is_moving(), what);
		if(!motion_.is_out())
			return;
		const Shape is{motion_.get_pair(pill_).second_};
		const Shape wanted{motion_.get_target(pill_)};
		check(abs(is.x_ - wanted.x_) + abs(is.y_ - wanted.y_) + abs(is.width_ - wanted.width_) + abs(is.height_ - wanted.height_) < .3f, what);
	}
};

void test_motion() {
	Run run{};
	run.go(Place::Below);
	run.advance(1.2f);
	run.check_rest("opens");
	check(run.motion_.get_growth() == 1.f, "grown");

	// Between the panel and the ball it never touches the pill.
	run.least_gap_ = 1e6f;
	run.go(Place::Side);
	run.advance(1.2f);
	run.check_rest("rests beside the pill");
	check(run.least_gap_ > 6.4f, "clears the corner of the pill on the way to the side", run.least_gap_);
	run.least_gap_ = 1e6f;
	run.go(Place::Below);
	run.advance(1.2f);
	run.check_rest("opens from the side");
	check(run.least_gap_ > 6.4f, "clears the corner of the pill on the way back", run.least_gap_);

	run.go(Place::Inside);
	run.advance(1.2f);
	run.check_rest("melts from below");
	check(!run.motion_.is_out(), "is gone");
	run.go(Place::Side);
	run.advance(1.2f);
	run.check_rest("leaves at the side");
	run.go(Place::Inside);
	run.advance(1.2f);
	run.check_rest("melts at the side");
	check(!run.motion_.is_out(), "is gone from the side");

	mt19937                    random{7};
	uniform_int_distribution   place{0, 2};
	uniform_real_distribution  pause{.004f, .5f};
	uniform_int_distribution   pill{0, 5};
	for(int i{}; i < 4000; ++i) {
		run.go(static_cast<Place>(place(random)));
		run.advance(pause(random));
		if(i % 50 == 0) {
			run.advance(1.5f);
			run.check_rest("comes to rest after any interruptions");
		}
	}
	// The pill may be of another size while the drop is out.
	for(int i{}; i < 500; ++i) {
		const float width{array{38.f, 140.f, 248.f, 372.f, 560.f, 180.f}[static_cast<size_t>(pill(random))]};
		run.motion_.go(static_cast<Place>(place(random)), k_pill, 372.f, 84.f, 36.f);
		run.motion_.step(pause(random), {.x_ = 340.f - width * .5f, .y_ = 10.f, .width_ = width, .height_ = width == 372.f ? 148.f : 38.f, .radius_ = 19.f});
	}
	run.motion_.step(3.f, k_pill);
	run.check_rest("comes to rest whatever the pill did");
}

}

int main() {
	test_blend();
	test_gap();
	test_boxes();
	test_motion();
	printf("%d failures\n", failures);
	return failures == 0 ? 0 : 1;
}
