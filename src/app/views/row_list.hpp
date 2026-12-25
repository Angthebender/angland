#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "graphics/image.hpp"
#include "scene/context.hpp"

/// @brief A scrolling list of things to choose from. Only the rows in sight have nodes, so it may be of any length.
class RowList {
public:
	static constexpr float k_row{40.f};

	struct Item {
		std::string_view icon_{}; // in glyph-icons, may be empty
		std::string      text_{};
		std::string      note_{};   // small, at the right
		std::string      detail_{}; // a second line
		std::shared_ptr<const Image::Pixels> picture_{}; // instead of the icon
	};

	struct Desc {
		FontHandle font_{};
		FontHandle note_font_{};
		FontHandle detail_font_{};
		float      x_{}, y_{};
		float      row_{k_row};
		float      most_rows_{5.5f}; // half a row says that there is more
		void (*    on_choose_)(size_t index){}; // may stop the list
		void (*    on_remove_)(size_t index){}; // shows a cross at the end of each row; may stop the list
	};

	RowList() = default;

	/// @brief Lists are pinned; their nodes hold callbacks bound to them.
	RowList(const RowList&) = delete;

	/// @brief Lists are pinned; their nodes hold callbacks bound to them.
	RowList& operator=(const RowList&) = delete;

	/// @brief Builds the list in `parent`, replacing the one started before.
	void start(Object::Context& ctx, Object::Handle parent, const Desc& desc, std::vector<Item> items, float scroll = 0.f);

	/// @brief Destroys the nodes. Does nothing if not started.
	void stop();

	/// @brief Returns the height of a list of `count` rows.
	[[nodiscard]] static float get_height(size_t count, float most_rows = 5.5f, float row = k_row);

	/// @brief Returns how far it is scrolled, to go on from there after a new start.
	[[nodiscard]] float get_scroll() const { return scroll_y_; }

private:
	void on_scroll(const Object::Event& e);

	void on_row(const Object::Event& e);

	void on_cross(const Object::Event& e);

	void place();

	Object::Handle make_row(size_t index);

	Object::Context*            ctx_{};
	Desc                        desc_{};
	std::vector<Item>           items_{};
	std::vector<Object::Handle> rows_{}; // empty while out of sight
	Object::Handle              viewport_{}, strip_{};
	float                       scroll_y_{};
};
