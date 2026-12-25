#include "app/settings.hpp"

#include <algorithm>
#include <utility>

#include "config/config.hpp"
#include "utils/log.hpp"

using namespace std;

namespace {

Settings::AppSettings settings{};

}

namespace Settings {

const AppSettings& get_settings() {
	return settings;
}

Color get_tint() {
	Color color{Config::get_config().color};
	color[3] = max(color[3], Glass::k_min_alpha);
	return color;
}

Glass::Look get_glass() {
	const Config::AnglandConfig& config{Config::get_config()};
	// The last step below solid still lets something through.
	constexpr float k_solid{.995f};
	return {
		.liquid_ = min(config.liquid, Config::k_glass_max),
		.frost_  = min(config.frost, Config::k_glass_max),
		.is_on_  = config.color.get_rgba()[3] < k_solid,
		.alpha_  = get_tint().get_rgba()[3],
	};
}

void set_memory_in_bytes(bool is_in_bytes) {
	settings.is_memory_in_bytes_ = is_in_bytes;
}

void init() {
	const Config::AnglandConfig& config{Config::get_config()};
	settings.fps_     = config.fps;
	settings.anchor_top_ = static_cast<float>(clamp(config.anchor_top, Config::k_anchor_top_min, Config::k_anchor_top_max));
	settings.is_blur_ = config.blur;
	settings.is_24h_  = config.twenty_four_h;
	settings.is_memory_in_bytes_ = config.memory_in_bytes;
	settings.resting_page_ = config.resting_page == Config::k_resting_glance ? StateType::Custom : StateType::Clock;

	settings.custom_interval_ =
		clamp(config.custom_interval, Config::k_custom_interval_min, Config::k_custom_interval_max);
	settings.custom_workspaces_ =
		clamp(config.custom_workspaces, Config::k_custom_workspaces_min, Config::k_custom_workspaces_max);
	settings.custom_gap_ = clamp(config.custom_gap, Config::k_custom_gap_min, Config::k_custom_gap_max);

	settings.custom_items_.clear();
	for(const CustomItem item : config.custom_items) {
		if(to_underlying(item) >= Config::k_custom_item_count) {
			Log::logger(Log::LogLevel::Warning, "Settings: unknown custom item {}", to_underlying(item));
			continue;
		}
		if(ranges::find(settings.custom_items_, item) == settings.custom_items_.end())
			settings.custom_items_.push_back(item);
	}
}

}
