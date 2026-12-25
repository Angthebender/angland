#include "row_list.hpp"

#include <algorithm>
#include <utility>

#include "app/island.hpp"
#include "app/views/panel.hpp"
#include "widgets.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_row_radius{14.f};
constexpr float k_inset{10.f};
constexpr float k_icon{18.f};
constexpr float k_most_note{150.f};
constexpr float k_text{Panel::k_content - 2.f * k_inset};

}

void RowList::start(Object::Context& ctx, Handle parent, const Desc& desc, vector<Item> items) {
	stop();
	ctx_      = &ctx;
	desc_     = desc;
	items_    = std::move(items);
	scroll_y_ = 0.f;
	rows_.assign(items_.size(), {});
	viewport_ = ctx.create_group(parent,
		{.x_ = desc.x_, .y_ = desc.y_, .width_ = Panel::k_content, .height_ = get_height(items_.size(), desc.most_rows_)});
	ctx.set_clip(viewport_, true);
	ctx.set_clickable(viewport_, true); // a near miss does nothing, rather than close the page
	ctx.on(viewport_, Object::EventType::Scroll, Object::EventCallback::bind<&RowList::on_scroll>(*this));
	strip_ = ctx.create_group(viewport_, {.width_ = Panel::k_content});
	place();
}

void RowList::stop() {
	if(!ctx_)
		return;
	ctx_->destroy(viewport_);
	viewport_ = strip_ = {};
	rows_.clear();
	items_.clear();
	ctx_ = nullptr;
}

float RowList::get_height(size_t count, float most_rows) {
	return min(static_cast<float>(count), most_rows) * k_row;
}

void RowList::on_scroll(const Object::Event& e) {
	scroll_y_ += e.dy_;
	place();
	Island::request_redraw(true);
}

void RowList::on_row(const Object::Event& e) {
	if(e.tag_ < items_.size() && desc_.on_choose_)
		desc_.on_choose_(e.tag_);
}

void RowList::place() {
	const float visible{get_height(items_.size(), desc_.most_rows_)};
	scroll_y_ = clamp(scroll_y_, 0.f, max(0.f, static_cast<float>(items_.size()) * k_row - visible));
	ctx_->set_pos(strip_, 0.f, -scroll_y_);
	for(size_t i{}; i < rows_.size(); ++i) {
		const float top{static_cast<float>(i) * k_row - scroll_y_};
		const bool  is_visible{top + k_row > 0.f && top < visible};
		if(is_visible && !rows_[i])
			rows_[i] = make_row(i);
		else if(!is_visible && rows_[i])
			ctx_->destroy(exchange(rows_[i], {}));
	}
}

Handle RowList::make_row(size_t index) {
	const Item&  item{items_[index]};
	const Handle row{Panel::make_button(*ctx_,
		strip_,
		{.y_ = static_cast<float>(index) * k_row, .width_ = Panel::k_content, .height_ = k_row},
		k_row_radius,
		Panel::Style::Plain,
		Object::EventCallback::bind<&RowList::on_row>(*this),
		static_cast<uint32_t>(index))};
	ctx_->set_layout(row,
		{.padding_ = Object::Insets::xy(k_inset, 0.f), .spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center});
	float space{k_text};
	if(!item.icon_.empty()) {
		Panel::make_icon(*ctx_, row, item.icon_, k_icon, Panel::k_primary);
		space -= k_icon + Panel::k_gap;
	}
	const Handle left{Panel::make_box(*ctx_, row, {})};
	ctx_->set_size_mode(left, Object::Axis::Horizontal, Object::SizeMode::Grow);
	if(!item.note_.empty()) {
		const Handle note{Widgets::make_text(*ctx_, row, desc_.note_font_, Panel::k_secondary)};
		ctx_->text(note).set_text(Widgets::elide(item.note_, desc_.note_font_, k_most_note));
		space -= ctx_->text(note).get_texture_width() + Panel::k_gap;
	}
	ctx_->text(Widgets::make_text(*ctx_, left, desc_.font_, Panel::k_primary)).set_text(Widgets::elide(item.text_, desc_.font_, space));
	return row;
}
