#pragma once

// Private to the effects layer: what each compositor backend provides to the dispatcher.

namespace CompositorEffects::Detail {

enum class Event : unsigned char {
	None,
	Reapply, // the compositor dropped its rules, e.g. on a config reload
	Closed,
};

struct Backend {
	bool (*start_)(){};
	void (*stop_)(){};
	int (*get_fd_)(){};
	Event (*process_)(){};
	/// Asks the compositor to blur only where the surface's alpha is above threshold; true on success.
	bool (*apply_)(float threshold){};
	/// Gap the compositor keeps above tiled windows; null if it has none or cannot tell.
	int (*get_window_gap_)(){};
};

[[nodiscard]] const Backend& hyprland_backend();
[[nodiscard]] const Backend& swayfx_backend();

}
