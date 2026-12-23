#pragma once

#include <cstdint>

#include "scene/spring.hpp"
#include "utils/liquid.hpp"

// How a drop leaves the pill, travels and comes back. It knows shapes and springs, nothing about what is drawn in them.
// What happens next only depends on where the drop is and how fast, never on a clock, so it can turn around anywhere.
class DropMotion {
public:
	enum class Place : uint8_t {
		Inside, // part of the pill
		Side,   // a ball at the right end of the pill
		Below,  // a panel under the pill
	};

	static constexpr float k_ball{38.f};     // diameter at rest: the height of the pill
	static constexpr float k_side_gap{8.f};  // between the pill and the ball
	static constexpr float k_below_gap{10.f}; // between the pill and the panel

	/// @brief Heads for `place`; `pill` is what the pill looks like now, the rest is the size of the panel.
	void go(Place place, const Liquid::Shape& pill, float width = 0.f, float height = 0.f, float radius = 0.f);

	/// @brief Puts the drop back into the pill at once.
	void reset();

	/// @brief Goes on by `seconds`. `pill` is what the pill looks like now.
	void step(float seconds, const Liquid::Shape& pill);

	/// @brief Returns where the drop is or is heading.
	[[nodiscard]] Place get_place() const { return place_; }

	/// @brief Returns false while the drop is a part of the pill that cannot be told apart.
	[[nodiscard]] bool is_out() const { return is_out_ && !is_waiting_; }

	/// @brief Returns true while something moves.
	[[nodiscard]] bool is_moving() const { return is_moving_; }

	/// @brief Returns the drop and the pill, in the coordinates of `pill`. The pill gives a little as the drop leaves.
	[[nodiscard]] Liquid::Pair get_pair(const Liquid::Shape& pill) const;

	/// @brief Returns where the drop comes to rest next to a pill `width` wide.
	[[nodiscard]] Liquid::Shape get_target(const Liquid::Shape& pill) const;

	/// @brief Returns how much of its panel the drop has grown to, in [0, 1].
	[[nodiscard]] float get_growth() const;

	/// @brief Returns true once the ball is round, free and almost at its place beside the pill.
	[[nodiscard]] bool is_ball_ready() const;

private:
	struct Value {
		float now_{}, speed_{}, to_{};

		void snap(float v) { *this = {.now_ = v, .speed_ = 0.f, .to_ = v}; }
	};

	[[nodiscard]] Liquid::Shape get_shape(const Liquid::Shape& pill) const;

	void aim(const Liquid::Shape& pill);

	Place place_{Place::Inside};
	bool  is_out_{};
	bool  is_moving_{};
	bool  is_held_{};      // still hanging on the pill by a neck
	bool  is_waiting_{};   // new, and the pill is not back to its shape yet
	bool  is_from_side_{}; // melts into the end of the pill instead of its lower edge

	float panel_width_{}, panel_height_{}, panel_radius_{};

	// The center of the drop: across, 0 is the middle of the pill and 1 the place beside it, whatever the pill's width;
	// down, in pixels from the middle of the resting pill.
	Value across_{}, down_{};
	Value width_{}, height_{}, radius_{};
	Value reach_{};   // how far a neck holds
	Value squeeze_{}; // how much thinner the pill is
	const Spring* travel_{};
	const Spring* size_{};
};
