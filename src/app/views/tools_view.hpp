#pragma once

#include <array>
#include <cstdint>

#include "app/views/widgets.hpp"
#include "scene/context.hpp"

// Collapsed page with a round button for each page that has no place of its own in the pill.
namespace ToolsView {

enum class Tool : uint8_t {
	Apps,
	Calendar,
	Weather,
	Timer,
	Wallpaper,
	Activity,
	Controls,
	Settings,
	Power,
};

inline constexpr std::array k_tools{
	Tool::Apps, Tool::Calendar, Tool::Weather, Tool::Timer, Tool::Wallpaper, Tool::Activity, Tool::Controls, Tool::Settings,
	Tool::Power};

inline constexpr float k_button{30.f};
inline constexpr float k_margin{(Widgets::k_page_height - k_button) / 2.f}; // the outer buttons sit in the round ends
inline constexpr float k_gap{8.f};

/// @brief Returns the width of the page, which grows with the plugins that have a button there.
[[nodiscard]] float get_width();

/// @brief Builds the page inside `page`, a zero-width group whose x is the page center. `on_open` runs when a tool is
/// clicked; `on_drag` gets the drags that begin on a button.
void start(Object::Context& ctx, Object::Handle page, void (*on_open)(Tool), void (*on_drag)(const Object::Event&));

/// @brief Destroys the page's nodes.
void stop();

[[nodiscard]] bool is_alive();

/// @brief Shows which state the plugins are in.
void refresh_plugins();

/// @brief Shows the weather as it is known now.
void refresh_weather();

}
