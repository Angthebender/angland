#pragma once

#include <optional>
#include <string>

#include <cstdint>

#include "app/views/tools_view.hpp"
#include "scene/context.hpp"
#include "utils/struct.hpp"

// Collapsed island: the clock, with the tools (drag right) and the custom page, called Glance (drag left).
namespace SwipeView {

/// @brief Font handles used by the collapsed pages.
struct Fonts {
	FontHandle clock_{};
};

/// @brief Registers the context, fonts and page callback.
/// `on_page` runs when a swipe settles or the shown page changes width.
/// `on_tool` runs when a tool is clicked, `on_lift` while the pill is dragged up, with the distance (negative), and once more on release.
void init(Object::Context& ctx,
	const Fonts&           fonts,
	void (*on_page)(StateType),
	void (*on_lift)(float dy, bool is_released),
	void (*on_tool)(ToolsView::Tool));

/// @brief Builds the pages on the background, showing `page` (Clock, Tools or Custom).
void start(Object::Handle bg, StateType page);

/// @brief Destroys the pages and unbinds the drag handlers.
void stop();

/// @brief Shows what the plugins say now, on the pages that are there.
void refresh_plugins();

/// @brief Returns the plugin whose text or icon is at `x` and that a click means something to, or an empty string.
[[nodiscard]] std::string get_plugin_at(float x);

/// @brief Returns the page that belongs to what Glance shows at `x`, or nullopt.
[[nodiscard]] std::optional<StateType> get_page_at(float x);

/// @brief Returns true if Glance shows the brightness at `x`, so that scrolling there is meant for it.
[[nodiscard]] bool is_on_brightness(float x);

/// @brief Returns true if the page would take the cover over from the player.
[[nodiscard]] bool takes_parts(StateType page);

/// @brief Returns the island width in pixels for a collapsed page.
[[nodiscard]] uint32_t get_width(StateType state);

}
