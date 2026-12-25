#pragma once

#include "scene/context.hpp"

// The bars for brightness and volume, as Control Center and the Sound page show them. Only one page is open at a time.
namespace Levels {

/// @brief What a bar sets.
enum class Id : uint8_t {
	Display,
	Sound,
};

inline constexpr float k_height{40.f};

/// @brief Appends a bar to `parent` and shows the current level.
void start(Object::Context& ctx, Object::Handle parent, Id id, float width);

/// @brief Shows what the system says now, unless the user is moving the bar.
void sync(Id id, bool should_animate);

/// @brief Forgets the bars; call it when their parent goes away.
void stop();

}
