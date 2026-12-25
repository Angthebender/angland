#pragma once

#include <string>
#include <vector>

#include "app/plugins.hpp"
#include "scene/context.hpp"

/// @brief The plugins of one place as items of a row: an icon, a text, or both.
class PluginItems {
public:
	PluginItems() = default;
	PluginItems(const PluginItems&)            = delete;
	PluginItems& operator=(const PluginItems&) = delete;

	/// @brief Creates the items at the end of `row`, which lays them out.
	void start(Object::Context& ctx, Object::Handle row, FontHandle font, Plugins::Place place);

	/// @brief Forgets the items; the row takes them with it.
	void stop();

	/// @brief Shows what the plugins say now; returns true if that changed something.
	bool refresh();

	/// @brief Returns true if at least one can be seen.
	[[nodiscard]] bool has_visible() const;

	/// @brief Returns the id of the item at `x`, `margin` pixels around it included, or an empty string.
	[[nodiscard]] std::string get_at(float x, float margin) const;

private:
	struct Item {
		std::string     id_{};
		Object::Handle  group_{}, value_{}, icon_{};
		Plugin::Reading reading_{};
	};

	Object::Context*  context_{};
	FontHandle        font_{};
	Plugins::Place    place_{};
	std::vector<Item> items_{};

	void show(Item& item, const Plugin::Reading& reading);
};

/// @brief Loads the icon of a plugin as a mask; returns false if there is none.
bool load_plugin_icon(Object::Context& ctx, Object::Handle image, const std::string& path, float size);
