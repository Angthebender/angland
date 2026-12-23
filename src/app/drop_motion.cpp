#include "app/drop_motion.hpp"

#include <algorithm>
#include <cmath>

using namespace std;

namespace {

constexpr float k_round_until{26.f};  // half the drop's shorter side, in pixels
constexpr float k_corners_from{56.f};
constexpr float k_core{24.f};       // diameter inside the pill
constexpr float k_core_down{1.f};   // it starts low, so the lower edge bulges and the upper one does not
constexpr float k_pill_half{19.f};
constexpr float k_hang{62.f};       // how far down a drop would hang if its neck held
constexpr float k_side_pull{8.f};   // how far past its place a ball is pulled until its neck snaps
constexpr float k_below_reach{17.f};
constexpr float k_side_reach{11.f};
constexpr float k_melt_reach{9.f};
constexpr float k_least_reach{4.f}; // too short for the gaps at rest; keeps every contact round
constexpr float k_squeeze{1.5f};
constexpr float k_settle_speed{45.f}; // pixels per second the pill's edge gets when it swallows the drop

constexpr float k_small{90.f};      // a drop up to this wide counts as a ball
constexpr float k_clear_down{24.f}; // from here on a ball beside the pill may swing under it
constexpr float k_free_down{k_pill_half + 6.f}; // the upper edge of a drop that may swell
constexpr float k_beside{.65f};     // so far across, a ball under the pill may rise

constexpr float k_deep{16.f};       // so far in, the surface of the pill closes over the drop
constexpr float k_swallowed{6.f};   // so far below the surface not even the shortest neck shows

constexpr float k_most_height{48.f};
constexpr float k_least_width{100.f};
constexpr float k_into_panel{.4f};  // a growing panel takes the ball further in, away from its corner

constexpr float k_substep{.004f};   // seconds; the turns above depend on the place
constexpr float k_rest{.05f};

// How far from the middle of the pill the ball rests.
float get_beside(const Liquid::Shape& pill) {
	return pill.width_ * .5f + DropMotion::k_side_gap + DropMotion::k_ball * .5f;
}

// Where the round end of the pill has its center, as a share of that.
float get_end(const Liquid::Shape& pill) {
	return max(pill.width_ * .5f - k_pill_half, 0.f) / get_beside(pill);
}

// A pill that is still a panel, or still a dot, has to become a pill before something can drip from it.
bool is_pill(const Liquid::Shape& pill) {
	return pill.height_ < k_most_height && pill.width_ > k_least_width;
}

// How deep a drop lies in the pill.
float get_depth(const Liquid::Shape& pill, const Liquid::Shape& drop) {
	return -Liquid::get_distance(pill, drop.x_ + drop.width_ * .5f, drop.y_ + drop.height_ * .5f) -
		max(drop.width_, drop.height_) * .5f;
}

}

void DropMotion::reset() {
	*this = {};
}

void DropMotion::go(const Place place, const Liquid::Shape& pill, const float width, const float height, const float radius) {
	if(place == Place::Below) {
		if(place_ == place && width == panel_width_ && height == panel_height_ && radius == panel_radius_)
			return;
		panel_width_  = width;
		panel_height_ = height;
		panel_radius_ = radius;
	} else if(place_ == place) {
		return;
	}
	if(place == Place::Inside)
		is_from_side_ = across_.now_ > .5f;
	else if(is_waiting_)
		is_from_side_ = place == Place::Side;
	place_     = place;
	is_moving_ = true;
	if(is_out_ || place == Place::Inside)
		return;
	is_out_ = is_held_ = is_waiting_ = true;
	is_from_side_      = place == Place::Side;
	across_.snap(is_from_side_ ? get_end(pill) : 0.f);
	down_.snap(is_from_side_ ? 0.f : k_core_down);
	width_.snap(k_core);
	height_.snap(k_core);
	radius_.snap(k_ball * .5f);
	reach_.snap(0.f);
}

Liquid::Shape DropMotion::get_shape(const Liquid::Shape& pill) const {
	const float x{pill.x_ + pill.width_ * .5f + across_.now_ * get_beside(pill)};
	const float y{pill.y_ + k_pill_half + down_.now_};
	const float w{max(width_.now_, 1.f)};
	const float h{max(height_.now_, 1.f)};
	// A small drop is round like any liquid; it takes the corners of the panel only as it swells.
	const float half{min(w, h) * .5f};
	const float swell{clamp((half - k_round_until) / (k_corners_from - k_round_until), 0.f, 1.f)};
	const float radius{lerp(half, min(radius_.now_, half), swell * swell * (3.f - 2.f * swell))};
	return {.x_ = x - w * .5f, .y_ = y - h * .5f, .width_ = w, .height_ = h, .radius_ = radius};
}

Liquid::Pair DropMotion::get_pair(const Liquid::Shape& pill) const {
	Liquid::Pair pair{.first_ = pill, .second_ = {}, .blend_ = 0.f};
	pair.first_.height_ -= squeeze_.now_;
	if(is_out()) {
		pair.second_ = get_shape(pill);
		pair.blend_  = Liquid::get_blend(Liquid::get_gap(pair.first_, pair.second_), max(reach_.now_, k_least_reach));
	}
	return pair;
}

Liquid::Shape DropMotion::get_target(const Liquid::Shape& pill) const {
	const float center{pill.x_ + pill.width_ * .5f};
	if(place_ == Place::Below)
		return {.x_  = center - panel_width_ * .5f,
			.y_      = pill.y_ + 2.f * k_pill_half + k_below_gap,
			.width_  = panel_width_,
			.height_ = panel_height_,
			.radius_ = panel_radius_};
	return {.x_ = pill.x_ + pill.width_ + k_side_gap, .y_ = pill.y_, .width_ = k_ball, .height_ = k_ball, .radius_ = k_ball * .5f};
}

float DropMotion::get_growth() const {
	if(place_ != Place::Below || is_held_ || panel_width_ <= k_ball)
		return 0.f;
	return clamp((width_.now_ - k_ball) / (panel_width_ - k_ball), 0.f, 1.f);
}

bool DropMotion::is_ball_ready() const {
	return place_ == Place::Side && !is_held_ && width_.now_ < k_ball + 4.f && abs(across_.now_ - 1.f) < .1f && down_.now_ < 10.f;
}

void DropMotion::aim(const Liquid::Shape& pill) {
	const float beside{get_beside(pill)};
	const bool  is_ball{width_.now_ < k_small && height_.now_ < k_small};
	const float gap{Liquid::get_gap(pill, get_shape(pill))};

	squeeze_.to_ = is_held_ && place_ != Place::Inside ? k_squeeze : 0.f;
	const auto resize = [this](const float width, const float height, const float radius) {
		width_.to_  = width;
		height_.to_ = height;
		radius_.to_ = radius;
	};

	if(place_ == Place::Inside) {
		travel_ = &Springs::k_melt;
		size_   = &Springs::k_gather;
		reach_.to_ = gap < -k_deep ? 0.f : k_melt_reach;
		is_held_   = gap < reach_.now_;
		if(!is_ball) {
			resize(k_ball, k_ball, k_ball * .5f);
			down_.to_   = k_hang;
			across_.to_ = 0.f;
			return;
		}
		// Into the nearest part of the pill, where it is swallowed.
		across_.to_ = !is_from_side_ ? 0.f : pill.height_ < k_most_height ? get_end(pill) : k_into_panel;
		down_.to_   = 0.f;
		if(gap < 0.f)
			resize(k_core, k_core, k_ball * .5f);
		else
			resize(k_ball, k_ball, k_ball * .5f);
		return;
	}

	if(is_held_ && gap >= max(reach_.now_ * .98f, k_least_reach) && reach_.to_ > 0.f)
		is_held_ = false; // the neck snaps
	if(is_held_) {
		travel_ = &Springs::k_pull;
		size_   = &Springs::k_pull;
		if(is_waiting_ && !is_pill(pill)) {
			across_.snap(is_from_side_ ? get_end(pill) : 0.f);
			squeeze_.to_ = 0.f;
			return;
		}
		is_waiting_ = false;
		resize(k_ball, k_ball, k_ball * .5f);
		if(place_ == Place::Side) {
			reach_.to_  = k_side_reach;
			across_.to_ = 1.f + k_side_pull / beside;
			down_.to_   = 0.f;
		} else {
			reach_.to_  = k_below_reach;
			across_.to_ = 0.f;
			down_.to_   = k_hang;
		}
		return;
	}

	reach_.to_ = 0.f;
	if(place_ == Place::Side) {
		travel_ = &Springs::k_gather;
		size_   = &Springs::k_gather;
		resize(k_ball, k_ball, k_ball * .5f);
		across_.to_ = 1.f;
		down_.to_   = is_ball && across_.now_ > k_beside ? 0.f : k_hang;
		return;
	}

	travel_ = &Springs::k_swell;
	size_   = &Springs::k_swell;
	down_.to_   = k_pill_half + k_below_gap + panel_height_ * .5f;
	across_.to_ = down_.now_ > k_clear_down ? 0.f : 1.f;
	if(across_.now_ < .3f)
		across_.to_ = 0.f;
	if(!is_ball || down_.now_ - height_.now_ * .5f > k_free_down)
		resize(panel_width_, panel_height_, panel_radius_);
	else
		resize(k_ball, k_ball, k_ball * .5f);
}

void DropMotion::step(float seconds, const Liquid::Shape& pill) {
	is_moving_ |= is_waiting_;
	while(is_moving_ && seconds > 0.f) {
		const float dt{min(seconds, k_substep)};
		seconds -= dt;
		if(is_out_)
			aim(pill);
		else
			squeeze_.to_ = 0.f;

		bool       is_at_rest{true};
		const auto move = [dt, &is_at_rest](Value& v, const Spring& spring, const float unit) {
			Springs::advance(v.now_, v.speed_, v.to_, spring, dt);
			if(abs(v.now_ - v.to_) < k_rest * unit && abs(v.speed_) < 10.f * k_rest * unit)
				v = {.now_ = v.to_, .speed_ = 0.f, .to_ = v.to_};
			else
				is_at_rest = false;
		};
		move(squeeze_, Springs::k_settle, .2f);
		if(is_out_) {
			move(across_, *travel_, .01f);
			move(down_, *travel_, 1.f);
			move(width_, *size_, 1.f);
			move(height_, *size_, 1.f);
			move(radius_, *size_, 1.f);
			move(reach_, Springs::k_reach, 1.f);
			if(place_ == Place::Inside && reach_.now_ <= k_least_reach &&
				get_depth(pill, get_shape(pill)) >= k_swallowed) {
				is_out_ = is_held_ = is_waiting_ = false;
				squeeze_.speed_ -= k_settle_speed;
				is_at_rest = false;
			}
		}
		is_moving_ = !is_at_rest;
	}
}
