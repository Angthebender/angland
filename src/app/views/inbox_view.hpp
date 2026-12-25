#pragma once

#include "app/views/panel.hpp"
#include "scene/context.hpp"

// The Notifications page: what came in, newest first. A click goes to the app, the cross takes one away.
namespace InboxView {

inline constexpr float k_width{Panel::k_width};
inline constexpr float k_radius{Panel::k_radius};

struct Fonts {
	FontHandle title_{};
	FontHandle label_{};
	FontHandle body_{};
	FontHandle caption_{};
};

/// @brief Returns the page height, which follows the number of messages.
[[nodiscard]] float get_height();

/// @brief Builds the page; `on_back` runs for the back button, `on_leave` when the user went to an app.
void start(Object::Context& ctx, Object::Handle page, const Fonts& fonts, void (*on_back)(), void (*on_leave)());

/// @brief Shows the messages as they are now; does nothing while the page is closed.
void refresh();

/// @brief Destroys the page.
void stop();

}
