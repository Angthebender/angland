#pragma once

#include "scene/context.hpp"
#include "utils/struct.hpp"

// The signs at the right end of the collapsed pill: a dot each for the microphone and the camera.
namespace StatusItems {

inline constexpr float k_dot{6.f};
inline constexpr float k_dot_gap{4.f};
inline constexpr float k_dot_alpha{.85f}; // they glow for hours, so not at full strength

/// @brief What apps do with the camera and the microphone.
struct Privacy {
	bool is_camera_on_{};
	bool is_mic_on_{};
	bool is_mic_muted_{};

	bool operator==(const Privacy&) const = default;
};

/// @brief Registers the context and what to run when the width changed.
void init(Object::Context& ctx, void (*on_resize)());

/// @brief Shows what is in use.
void set_privacy(const Privacy& privacy);

/// @brief Returns the width of all signs with their margin, 0 without any.
[[nodiscard]] float get_width();

/// @brief Tells how much of the time page is in view, in [0, 1]; its margin has room for the dots.
void set_clock_share(float share, const Timing* timing = nullptr);

/// @brief Builds the signs as the last child of the collapsed page's row.
void start(Object::Handle row, float clock_share);

/// @brief Destroys the signs.
void stop();

}
