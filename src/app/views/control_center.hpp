#pragma once

#include "app/views/panel.hpp"
#include "scene/context.hpp"

namespace ControlCenter {

inline constexpr float k_width{Panel::k_width};
inline constexpr float k_radius{Panel::k_radius};

/// @brief Returns the page height, which is smaller on machines without a backlight.
[[nodiscard]] float get_height();

/// @brief Fonts of the panels: titles, notes, names and captions.
struct Fonts {
	FontHandle major_font{};
	FontHandle minor_font{};
	FontHandle label_font{};
	FontHandle caption_font{};
};

struct Callbacks {
	void (*on_wifi_clicked)();
	void (*on_bt_clicked)();
	void (*on_date_clicked)();
	void (*on_weather_clicked)();
	void (*on_sound_clicked)();
	void (*on_inbox_clicked)();
	void (*on_power_clicked)();
	void (*on_settings_clicked)();
};

void start(Object::Context& ctx, Object::Handle page, Fonts fonts, Callbacks callbacks);

/// @brief Shows the weather as it is known now on its button; does nothing while the page is closed.
void refresh_weather();

/// @brief Shows how many notifications wait; does nothing while the page is closed.
void refresh_inbox();

void stop();

}
