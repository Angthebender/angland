#include "app/views/plugin_items.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "app/views/palette.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"
#include "graphics/image.hpp"
#include "graphics/renderer.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_icon{18.f};
constexpr float k_icon_gap{5.f};
constexpr float k_most_text{160.f};

Color color_of(Plugin::Level level) {
	switch(level) {
		case Plugin::Level::Normal: return Panel::k_primary;
		case Plugin::Level::Warning: return Palette::k_orange;
		case Plugin::Level::Error: return Panel::k_red;
	}
	return Panel::k_primary;
}

}

bool load_plugin_icon(Object::Context& ctx, Handle image, const string& path, float size) {
	const float scale{Renderer::get_text_scale()};
	const auto  px{path.empty() ? nullopt : Image::load_strip(path.c_str(), 1, max(1, static_cast<int>(lround(size * scale))))};
	if(px)
		ctx.image(image).set_pixels(px->width_, px->height_, px->format_, px->data_, scale);
	return px.has_value();
}

void PluginItems::start(Object::Context& ctx, Handle row, FontHandle font, Plugins::Place place) {
	stop();
	context_ = &ctx;
	font_    = font;
	place_   = place;
	for(const Plugins::Entry& entry : Plugins::get_entries(place)) {
		Item item{.id_ = entry.id_, .group_ = Panel::make_box(ctx, row, Widgets::row(k_icon_gap))};
		item.icon_ = Panel::make_image(ctx, item.group_, k_icon);
		if(!load_plugin_icon(ctx, item.icon_, entry.icon_, k_icon))
			ctx.destroy(exchange(item.icon_, {}));
		item.value_ = Widgets::make_text(ctx, item.group_, font, Panel::k_primary);
		show(items_.emplace_back(std::move(item)), entry.reading_);
	}
}

void PluginItems::stop() {
	items_.clear();
}

void PluginItems::show(Item& item, const Plugin::Reading& reading) {
	item.reading_ = reading;
	context_->set_visible(item.group_, reading.is_shown_ && (item.icon_ || !reading.text_.empty()));
	context_->set_visible(item.value_, !reading.text_.empty());
	context_->text(item.value_).set_text(Widgets::elide(reading.text_, font_, k_most_text)).set_color(color_of(reading.level_));
	if(item.icon_)
		context_->image(item.icon_).set_tint(color_of(reading.level_));
}

bool PluginItems::refresh() {
	bool has_changed{};
	if(items_.empty())
		return false;
	for(const Plugins::Entry& entry : Plugins::get_entries(place_))
		if(const auto it{ranges::find(items_, entry.id_, &Item::id_)}; it != items_.end() && it->reading_ != entry.reading_) {
			show(*it, entry.reading_);
			has_changed = true;
		}
	return has_changed;
}

bool PluginItems::has_visible() const {
	return ranges::any_of(items_, [](const Item& i) { return i.reading_.is_shown_ && (i.icon_ || !i.reading_.text_.empty()); });
}

string PluginItems::get_at(float x, float margin) const {
	for(const Item& item : items_) {
		const Frame area{context_->get_absolute_frame(item.group_)};
		if(item.reading_.is_shown_ && x >= area.x_ - margin && x < area.x_ + area.width_ + margin)
			return item.id_;
	}
	return {};
}
