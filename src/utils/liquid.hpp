#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

// The geometry of two rounded rectangles that touch like drops of water. `basic.glsl` draws the same shape; the
// compositor's blur region is cut from it here.
namespace Liquid {

struct Shape {
	float x_{}, y_{}, width_{}, height_{}, radius_{};

	bool operator==(const Shape&) const = default;
};

/// @brief Two shapes and how far they reach for each other; with a blend of 0 they only overlap.
struct Pair {
	Shape first_{}, second_{};
	float blend_{};

	bool operator==(const Pair&) const = default;
};

/// @brief Returns the radius a shape can really have.
[[nodiscard]] inline float get_radius(const Shape& s) {
	return std::clamp(s.radius_, 0.f, std::max(0.f, std::min(s.width_, s.height_) * .5f));
}

/// @brief Returns how far a point is from the outline, negative inside.
[[nodiscard]] inline float get_distance(const Shape& s, const float x, const float y) {
	const float r{get_radius(s)};
	const float qx{std::abs(x - s.x_ - s.width_ * .5f) - s.width_ * .5f + r};
	const float qy{std::abs(y - s.y_ - s.height_ * .5f) - s.height_ * .5f + r};
	return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
}

/// @brief Returns the space between two outlines, negative once they overlap.
[[nodiscard]] inline float get_gap(const Shape& a, const Shape& b) {
	const float ra{get_radius(a)};
	const float rb{get_radius(b)};
	const auto  apart = [&](const float from_a, const float size_a, const float from_b, const float size_b) {
		const float between{std::abs(from_a + size_a * .5f - from_b - size_b * .5f)};
		return between - size_a * .5f - size_b * .5f + ra + rb;
	};
	const float dx{apart(a.x_, a.width_, b.x_, b.width_)};
	const float dy{apart(a.y_, a.height_, b.y_, b.height_)};
	return std::hypot(std::max(dx, 0.f), std::max(dy, 0.f)) + std::min(std::max(dx, dy), 0.f) - ra - rb;
}

/// @brief Smooth minimum of two distances: the plain one where they differ by more than `blend`.
[[nodiscard]] inline float merge(const float a, const float b, const float blend) {
	if(blend <= 0.f)
		return std::min(a, b);
	const float h{std::max(blend - std::abs(a - b), 0.f) / blend};
	return std::min(a, b) - h * h * blend * .25f;
}

/// @brief Returns how far a point is from the outline of the pair, negative inside.
[[nodiscard]] inline float get_distance(const Pair& p, const float x, const float y) {
	return merge(get_distance(p.first_, x, y), get_distance(p.second_, x, y), p.blend_);
}

// Two outlines `gap` apart are one shape while the blend is larger than twice the gap.
inline constexpr float k_wet{1.5f};     // blend at contact, in reaches
inline constexpr float k_recoil{.6f};   // after the snap the two tips are gone within this share of the reach

/// @brief Returns the blend for a gap: a neck holds until the gap is `reach`, snaps there, and right after that both
/// outlines are plain again.
[[nodiscard]] inline float get_blend(const float gap, const float reach) {
	if(reach <= 0.f)
		return 0.f;
	const float t{std::max(gap, 0.f) / reach};
	if(t <= 1.f)
		return reach * (k_wet + (2.f - k_wet) * t);
	const float left{std::max(1.f - (t - 1.f) / k_recoil, 0.f)};
	return 2.f * reach * left * left;
}

/// @brief A box in whole pixels: x, y, width, height.
using Box = std::array<int32_t, 4>;

namespace Detail {

struct Span {
	float from_{}, to_{};

	[[nodiscard]] bool is_empty() const { return to_ <= from_; }
};

[[nodiscard]] inline Span get_span(const Shape& s, const float y) {
	const float r{get_radius(s)};
	const float past{std::abs(y - s.y_ - s.height_ * .5f) - s.height_ * .5f + r}; // beyond the straight sides
	if(s.width_ <= 0.f || s.height_ <= 0.f || past > r + 1e-3f)
		return {};
	const float inset{past > 0.f ? r - std::sqrt(std::max(0.f, r * r - past * past)) : 0.f};
	return {s.x_ + inset, s.x_ + s.width_ - inset};
}

// The distance never changes faster than the position, so a step of its size cannot jump over the outline.
[[nodiscard]] inline float find_edge(const Pair& p, float x, const float y, const float direction) {
	constexpr float k_least_step{.1f};
	for(float d{get_distance(p, x, y)}; d < 0.f; d = get_distance(p, x, y))
		x += direction * std::max(-d, k_least_step);
	return x - direction * k_least_step;
}

// Where the middle of a neck crosses the line at `y`.
[[nodiscard]] inline float get_neck(const Pair& p, const float y) {
	const auto facing = [](const float a, const float size_a, const float ra, const float b, const float size_b, const float rb) {
		const float low{std::max(a + ra, b + rb)};
		const float high{std::min(a + size_a - ra, b + size_b - rb)};
		if(low <= high)
			return std::array{(low + high) * .5f, (low + high) * .5f};
		return a < b ? std::array{high, low} : std::array{low, high};
	};
	const Shape& a{p.first_};
	const Shape& b{p.second_};
	const float  ra{get_radius(a)};
	const float  rb{get_radius(b)};
	const auto   x{facing(a.x_, a.width_, ra, b.x_, b.width_, rb)};
	const auto   down{facing(a.y_, a.height_, ra, b.y_, b.height_, rb)};
	const float  length{down[1] - down[0]};
	return length == 0.f ? x[0] : std::lerp(x[0], x[1], std::clamp((y - down[0]) / length, 0.f, 1.f));
}

/// @brief Returns the one or two stretches of the pair on the line at `y`, from left to right.
[[nodiscard]] inline std::array<Span, 2> get_spans(const Pair& p, const float y) {
	Span a{get_span(p.first_, y)};
	Span b{get_span(p.second_, y)};
	if(p.blend_ > 0.f) {
		if(a.is_empty() && b.is_empty())
			if(const float x{get_neck(p, y)}; get_distance(p, x, y) < 0.f)
				a = {x, x + 1e-3f};
		for(Span* const s : {&a, &b})
			if(!s->is_empty())
				*s = {std::min(s->from_, find_edge(p, s->from_, y, -1.f)), std::max(s->to_, find_edge(p, s->to_, y, 1.f))};
	}
	if(b.is_empty())
		return {a, {}};
	if(a.is_empty())
		return {b, {}};
	if(a.from_ > b.from_)
		std::swap(a, b);
	if(b.from_ <= a.to_)
		return {Span{a.from_, std::max(a.to_, b.to_)}, Span{}};
	return {a, b};
}

}

/// @brief Fills `out` with boxes that cover the pair but never reach past its outline.
inline void get_boxes(const Pair& p, std::vector<Box>& out) {
	out.clear();
	const bool  has_second{p.second_.width_ > 0.f && p.second_.height_ > 0.f};
	const float swell{p.blend_ * .25f}; // the most a blend adds
	float       top{p.first_.y_};
	float       bottom{p.first_.y_ + p.first_.height_};
	if(has_second) {
		top    = std::min(top, p.second_.y_);
		bottom = std::max(bottom, p.second_.y_ + p.second_.height_);
	}
	const int first{static_cast<int>(std::ceil(top - swell))};
	const int last{static_cast<int>(std::floor(bottom + swell))};
	auto      above{Detail::get_spans(p, static_cast<float>(first))};
	for(int row{first}; row < last; ++row) {
		// A row lies inside where both its upper and its lower edge do.
		const auto below{Detail::get_spans(p, static_cast<float>(row + 1))};
		for(const Detail::Span& u : above)
			for(const Detail::Span& l : below) {
				if(u.is_empty() || l.is_empty())
					continue;
				const int left{static_cast<int>(std::ceil(std::max(u.from_, l.from_)))};
				const int right{static_cast<int>(std::floor(std::min(u.to_, l.to_)))};
				if(right <= left)
					continue;
				const auto same{std::find_if(out.end() - std::min<std::ptrdiff_t>(2, std::ssize(out)), out.end(),
					[&](const Box& b) { return b[0] == left && b[2] == right - left && b[1] + b[3] == row; })};
				if(same != out.end())
					++(*same)[3];
				else
					out.push_back({left, row, right - left, 1});
			}
		above = below;
	}
}

}
