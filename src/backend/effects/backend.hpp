#pragma once

// Private to the effects layer: what each compositor backend provides to the dispatcher.

#include <string_view>

namespace CompositorEffects::Detail {

enum class Event : unsigned char {
	None,
	Reapply, // the compositor dropped its rules, e.g. on a config reload
	Closed,
};

/// @brief Passes an event on to whoever listens.
void tell(std::string_view name, std::string_view data);

struct Backend {
	bool (*start_)(){};
	void (*stop_)(){};
	int (*get_fd_)(){};
	Event (*process_)(){};
	/// Asks the compositor to blur only where the surface's alpha is above threshold; true on success.
	bool (*apply_)(float threshold){};
	/// Gap the compositor keeps above tiled windows; null if it has none or cannot tell.
	int (*get_window_gap_)(){};
	/// Connector of the monitor in use; null if the backend cannot tell.
	std::string_view (*get_focused_monitor_)(){};
};

[[nodiscard]] const Backend& hyprland_backend();
[[nodiscard]] const Backend& swayfx_backend();

}
