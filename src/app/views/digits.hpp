#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "scene/context.hpp"
#include "utils/color.hpp"
#include "utils/struct.hpp"

/// @brief A time like "4:05.27" whose digits stand in cells of one width, so nothing moves while it counts. Only the
/// characters that changed are drawn again.
class Digits {
public:
	/// @brief Cell widths of a font, in logical pixels.
	struct Metrics {
		float digit_{};
		float mark_{};   // colon and point
		float height_{}; // line height
	};

	/// @brief Measures the cells `font` needs.
	[[nodiscard]] static Metrics measure(FontHandle font);

	/// @brief Returns the width of `text`.
	[[nodiscard]] static float get_width(std::string_view text, const Metrics& metrics);

	/// @brief Appends an empty time to `parent`; forgets, but does not destroy, the one started before.
	void start(Object::Context& ctx, Object::Handle parent, FontHandle font, const Metrics& metrics, const Color& color);

	/// @brief Forgets the nodes; whoever owns the parent destroys them.
	void stop();

	/// @brief Shows `text`: digits, colons and points.
	void set_text(std::string_view text);

	void set_color(const Color& color);

	/// @brief Returns the node holding the cells, sized to the text.
	[[nodiscard]] Object::Handle get_box() const { return box_; }

private:
	Object::Context*            ctx_{};
	Object::Handle              box_{};
	FontHandle                  font_{};
	Metrics                     metrics_{};
	Color                       color_{};
	std::string                 text_{};
	std::vector<Object::Handle> cells_{};
	std::vector<Object::Handle> glyphs_{};
};
