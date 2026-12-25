#pragma once

#include <cstdint>

#include "utils/struct.hpp"

namespace Island {

/// @brief Process-wide runtime state of the island.
struct IslandState {
	float     animation_scale_{1.f};
	float     current_priority_{};
	bool      should_redraw_{true};
	bool      is_running_{true};
	bool      is_hidden_{}; // out of sight behind the screen edge, at the user's wish
	StateType state_{StateType::Clock};
};

/// @brief Size of the island at rest (the clock page), before anything resizes it.
inline constexpr uint16_t k_rest_width{140};
/// @brief Height of the island at rest.
inline constexpr uint16_t k_rest_height{38};
/// @brief Corner radius of the island at rest.
inline constexpr float k_rest_radius{19.f};

/// @brief Strength of the light on the island's top left and bottom right edge.
inline constexpr float k_edge_light{.3f};

/// @brief Returns the strip at the screen edge that brings a hidden island back.
[[nodiscard]] constexpr Frame get_reveal_area(float surface_width) {
	constexpr float k_width{240.f};
	return {.x_ = (surface_width - k_width) * .5f, .y_ = 0.f, .width_ = k_width, .height_ = 2.f};
}

inline constexpr float k_priority_normal{0.f};
inline constexpr float k_priority_hover{1.f};
inline constexpr float k_priority_transition{2.f};
inline constexpr float k_priority_sys_info{3.f};
inline constexpr float k_priority_expended{5.f};

/// @brief Returns the process-wide island state.
[[nodiscard]] const IslandState& get_island();

/// @brief Requests whether the next frame should be drawn.
void request_redraw(bool should_redraw);

/// @brief Sets the current animation priority.
void set_priority(float priority);


/// @brief Sets the multiplier applied to animation durations.
void set_animation_scale(float scale);

/// @brief Makes the frame loop return after the current pass.
void quit();

/// @brief Records whether the user hid the island.
void set_hidden(bool is_hidden);

/// @brief Returns the active island state.
[[nodiscard]] StateType get_state();

/// @brief Switches the active island state.
void set_state(StateType state);

}
