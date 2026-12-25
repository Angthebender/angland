#pragma once

#include <cstdint>

#include "scene/context.hpp"
#include "utils/struct.hpp"

// A notification is one line in the pill: the picture, the title and the start of the text. Pointed at, it opens to the whole
// text and the app's buttons; a critical one is open from the start. A click goes to the app,
// a right click or a push upwards puts it away. It runs the service for the whole session and switches the island into
// StateType::Notification on its own.
namespace NotificationView {

inline constexpr float k_width{372.f};

struct Fonts {
	FontHandle title_{};
	FontHandle body_{};
};

/// @brief Starts the service if the settings want it.
void init(Object::Context& ctx, const Fonts& fonts);

/// @brief Follows the settings.
void apply_config();

void shutdown();

/// @brief Builds the current notification on the given background.
void start(Object::Handle bg);

/// @brief Stops its timer and destroys its nodes.
void stop();

/// @brief Tells it that the pill is free again, for those that had to wait.
void on_rest();

[[nodiscard]] float get_width();

[[nodiscard]] float get_height();

[[nodiscard]] float get_radius();

/// @brief Returns the fd of the thread that loads pictures, or -1.
[[nodiscard]] int get_fd();

/// @brief Takes over a picture.
void process();

}
