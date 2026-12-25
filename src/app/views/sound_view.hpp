#pragma once

#include <string_view>

#include "app/views/control_center.hpp"
#include "app/views/panel.hpp"
#include "backend/sysinfo/audio.hpp"
#include "scene/context.hpp"

// The Sound page: the volume, and which output and microphone are used.
namespace SoundView {

inline constexpr float k_width{Panel::k_width};
inline constexpr float k_radius{Panel::k_radius};

/// @brief Returns the page height, which follows the number of devices.
[[nodiscard]] float get_height();

/// @brief Returns the icon of a device, without an extension.
[[nodiscard]] std::string_view get_icon(SysInfo::AudioKind kind);

/// @brief Builds the page; `on_back` leads to where it was opened.
void start(Object::Context& ctx, Object::Handle page, const ControlCenter::Fonts& fonts, void (*on_back)());

/// @brief Shows whether the microphone is muted; does nothing while the page is closed.
void refresh_mic();

/// @brief Destroys the page.
void stop();

}
