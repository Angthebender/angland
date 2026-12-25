#pragma once

#include <cstdint>

#include "scene/context.hpp"
#include "utils/struct.hpp"

// A notification is one line on a card at the top right: the picture, the title and the start of the text. Pointed at, it
// opens to the whole text and the app's buttons; a critical one stays until it is answered. A click goes to the app, a right
// click takes it away, and pushed to the right it only leaves the screen: the Notifications page still has it.
namespace NotificationView {

inline constexpr float k_width{372.f};

struct Fonts {
	FontHandle title_{};
	FontHandle body_{};
};

/// @brief Starts the service if the settings want it.
void init(const Fonts& fonts);

/// @brief Follows the settings.
void apply_config();

void shutdown();

/// @brief Stops its timer and destroys its nodes.
void stop();

/// @brief Returns the fd of the thread that loads pictures, or -1.
[[nodiscard]] int get_fd();

/// @brief Takes over a picture.
void process();

}
