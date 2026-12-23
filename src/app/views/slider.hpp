#pragma once

#include <optional>
#include <string_view>

#include "scene/context.hpp"

struct Spring;

/// @brief Thick bar that fills from the left with a glyph inside it. Pulled past either end it stretches like rubber
/// and springs back; the level itself never leaves its range.
class Slider {
public:
	/// @brief Size and behavior of a slider.
	struct Desc {
		float width_{};
		float height_{};
		float min_{};                      // lowest level the user can set
		void (*on_change_)(float level){}; // the user moved it by a whole percent
		void (*on_release_)(){};           // a press or drag ended
	};

	Slider() = default;

	/// @brief Sliders are pinned; their nodes hold callbacks bound to them.
	Slider(const Slider&) = delete;

	/// @brief Sliders are pinned; their nodes hold callbacks bound to them.
	Slider& operator=(const Slider&) = delete;

	/// @brief Appends the slider to `parent`; it dies with its parent.
	void start(Object::Context& ctx, Object::Handle parent, const Desc& desc);

	/// @brief Forgets the nodes. Call it when the parent goes away.
	void stop();

	/// @brief Shows a level in [0, 1]; larger ones show as full.
	void set_level(float level, bool should_animate);

	/// @brief Shows the last frame of a strip. `center_y` is where the drawing's middle sits in its cell, from 0 to 1.
	void set_glyph(std::string_view file, int frames, float center_y);

	/// @brief Greys the fill, e.g. for a muted output.
	void set_dimmed(bool is_dimmed);

	/// @brief Turns input on or off.
	void set_enabled(bool is_enabled);

	/// @brief Returns true between start() and stop().
	[[nodiscard]] bool is_started() const { return ctx_ != nullptr; }

	/// @brief Returns true while the user holds it.
	[[nodiscard]] bool is_held() const { return is_held_; }

private:
	void on_pointer(const Object::Event& e);

	void on_scroll(const Object::Event& e);

	void pull_to(float x, bool should_follow);

	void change(float level, bool should_animate);

	void stretch(float by, const Spring& spring, float push);

	[[nodiscard]] float get_fill_width() const;

	Object::Context*   ctx_{};
	Desc               desc_{};
	Object::Handle     box_{}, track_{}, fill_{}, glyph_{}, glyph_filled_{};
	float              level_{};
	float              grab_{}; // pointer offset from the end of the fill
	std::optional<int> percent_{};
	bool               is_held_{};
	bool               is_enabled_{true};
};
