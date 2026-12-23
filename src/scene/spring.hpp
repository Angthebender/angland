#pragma once

#include <algorithm>
#include <cmath>

/// @brief Physical parameters of a spring animation.
struct Spring {
	float stiffness_{400.f};
	float damping_{32.f};
	float mass_{1.f};
};

namespace Springs {

// The island's own moves, from docs/DESIGN.md section 7.
inline constexpr Spring k_expand{224.f, 24.f, 1.f};
inline constexpr Spring k_collapse{322.f, 36.f, 1.f};
inline constexpr Spring k_drop{130.f, 18.f, 1.f}; // coming down from behind the screen edge
inline constexpr Spring k_press{816.f, 49.f, 1.f};
inline constexpr Spring k_rubber{322.f, 22.f, 1.f}; // something stretched past its end, let go

// A drop of the pill, see src/app/drop_motion.hpp.
inline constexpr Spring k_pull{340.f, 27.f, 1.f};    // hanging on its neck
inline constexpr Spring k_swell{224.f, 24.f, 1.f};   // free, growing into a panel
inline constexpr Spring k_gather{322.f, 31.f, 1.f};  // shrinking to a ball on its way to the side
inline constexpr Spring k_melt{380.f, 34.f, 1.f};    // back into the pill
inline constexpr Spring k_reach{1400.f, 70.f, 1.f};  // the neck itself
inline constexpr Spring k_settle{500.f, 26.f, 1.f};  // the pill's edge afterwards

inline constexpr Spring k_smooth{280.f, 28.f, 1.f};
inline constexpr Spring k_snappy{400.f, 32.f, 1.f};
inline constexpr Spring k_bouncy{300.f, 18.f, 1.f};
inline constexpr Spring k_gentle{200.f, 24.f, 1.f};

/// @brief Moves a value along its spring by `dt` seconds, exactly, whatever the length of the step.
inline void advance(float& value, float& velocity, const float target, const Spring& spring, const float dt) {
	const double k{std::max(spring.stiffness_, 1e-3f)};
	const double m{std::max(spring.mass_, 1e-4f)};
	const double c{std::max(spring.damping_, 0.f)};

	const double w0{std::sqrt(k / m)};
	const double zeta{c / (2.0 * std::sqrt(k * m))};
	const double x{static_cast<double>(value) - target};
	const double v{velocity};
	const double t{dt};

	double nx, nv;

	if(zeta < 1.0 - 1e-4) {
		const double wd{w0 * std::sqrt(1.0 - zeta * zeta)};
		const double a{zeta * w0};
		const double e{std::exp(-a * t)};
		const double cs{std::cos(wd * t)};
		const double sn{std::sin(wd * t)};
		const double b{(v + a * x) / wd};
		nx = e * (x * cs + b * sn);
		nv = e * ((b * wd - a * x) * cs - (x * wd + a * b) * sn);
	} else if(zeta > 1.0 + 1e-4) {
		const double s{std::sqrt(zeta * zeta - 1.0)};
		const double r1{-w0 * (zeta - s)};
		const double r2{-w0 * (zeta + s)};
		const double c2{(v - r1 * x) / (r2 - r1)};
		const double c1{x - c2};
		const double e1{std::exp(r1 * t)};
		const double e2{std::exp(r2 * t)};
		nx = c1 * e1 + c2 * e2;
		nv = c1 * r1 * e1 + c2 * r2 * e2;
	} else {
		const double e{std::exp(-w0 * t)};
		const double b{v + w0 * x};
		nx = e * (x + b * t);
		nv = e * (v - w0 * b * t);
	}

	value    = static_cast<float>(target + nx);
	velocity = static_cast<float>(nv);
}

}
