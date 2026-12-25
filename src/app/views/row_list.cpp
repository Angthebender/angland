#include "row_list.hpp"

#include <algorithm>
#include <utility>

#include "app/island.hpp"
#include "app/views/panel.hpp"
#include "graphics/renderer.hpp"
#include "widgets.hpp"

using namespace std;
using Object::EventType;
using Object::Handle;

namespace {

constexpr float k_row_radius{14.f};
constexpr float k_inset{10.f};
constexpr float k_icon{18.f};
constexpr float k_picture{32.f};
constexpr float k_picture_round{.25f};
constexpr float k_cross{24.f};
constexpr float k_cross_icon{10.f};
constexpr float k_line_gap{3.f};
constexpr float k_most_note{150.f};
constexpr float k_text{Panel::k_content - 2.f * k_inset};

}

void RowList::start(Object::Context& ctx, Handle parent, const Desc& desc, vector<Item> items, float scroll) {
	stop();
	ctx_      = &ctx;
	desc_     = desc;
	items_    = std::move(items);
	scroll_y_ = scroll;
	rows_.assign(items_.size(), {});
	viewport_ = ctx.create_group(parent,
		{.x_ = desc.x_, .y_ = desc.y_, .width_ = Panel::k_content, .height_ = get_height(items_.size(), desc.most_rows_, desc.row_)});
	ctx.set_clip(viewport_, true);
	ctx.set_clickable(viewport_, true); // a near miss does nothing, rather than close the page
	ctx.on(viewport_, EventType::Scroll, Object::EventCallback::bind<&RowList::on_scroll>(*this));
	strip_ = ctx.create_group(viewport_, {.width_ = Panel::k_content, .height_ = 0.f});
	place();
}

void RowList::stop() {
	if(!ctx_)
		return;
	ctx_->destroy(viewport_);
	viewport_ = strip_ = {};
	rows_.clear();
	items_.clear();
	scroll_y_ = 0.f;
	ctx_      = nullptr;
}

float RowList::get_height(size_t count, float most_rows, float row) {
	return min(static_cast<float>(count), most_rows) * row;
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

void RowList::on_cross(const Object::Event& e) {
	if(e.tag_ < items_.size() && desc_.on_remove_)
		desc_.on_remove_(e.tag_);
}

void RowList::place() {
	const float visible{get_height(items_.size(), desc_.most_rows_, desc_.row_)};
	scroll_y_ = clamp(scroll_y_, 0.f, max(0.f, static_cast<float>(items_.size()) * desc_.row_ - visible));
	ctx_->set_pos(strip_, 0.f, -scroll_y_);
	for(size_t i{}; i < rows_.size(); ++i) {
		const float top{static_cast<float>(i) * desc_.row_ - scroll_y_};
		const bool  is_visible{top + desc_.row_ > 0.f && top < visible};
		if(is_visible && !rows_[i])
			rows_[i] = make_row(i);
		else if(!is_visible && rows_[i])
			ctx_->destroy(exchange(rows_[i], {}));
	}
}

Handle RowList::make_row(size_t index) {
	const Item&  item{items_[index]};
	const auto   tag{static_cast<uint32_t>(index)};
	const Handle row{Panel::make_button(*ctx_,
		strip_,
		{.y_ = static_cast<float>(index) * desc_.row_, .width_ = Panel::k_content, .height_ = desc_.row_},
		k_row_radius,
		Panel::Style::Plain,
		Object::EventCallback::bind<&RowList::on_row>(*this),
		tag)};
	ctx_->set_layout(row,
		{.padding_ = Object::Insets::xy(k_inset, 0.f), .spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center});
	const bool has_detail{!item.detail_.empty()};
	float      space{k_text};
	if(item.picture_) {
		const Handle picture{ctx_->create_image(row, {.frame_ = {.width_ = k_picture, .height_ = k_picture}, .radius_ = k_picture * k_picture_round})};
		for(const Object::Axis axis : {Object::Axis::Horizontal, Object::Axis::Vertical})
			ctx_->set_size_mode(picture, axis, Object::SizeMode::Fixed);
		const Image::Pixels& px{*item.picture_};
		ctx_->image(picture).set_pixels(px.width_, px.height_, px.format_, px.data_, Renderer::get_text_scale());
		space -= k_picture + Panel::k_gap;
	} else if(!item.icon_.empty()) {
		const float  side{has_detail ? k_picture : k_icon};
		const Handle box{ctx_->create_rect(row,
			{.frame_  = {.width_ = side, .height_ = side},
			 .color_  = has_detail ? Panel::k_fill_hover : Panel::k_clear,
			 .radius_ = side * k_picture_round})};
		ctx_->set_layout(box, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
		Panel::make_icon(*ctx_, box, item.icon_, k_icon, Panel::k_primary);
		space -= side + Panel::k_gap;
	}
	const Handle left{Panel::make_box(*ctx_, row, {.spacing_ = k_line_gap, .dir_ = Object::Direction::Column})};
	ctx_->set_size_mode(left, Object::Axis::Horizontal, Object::SizeMode::Grow);
	if(!item.note_.empty()) {
		const Handle note{Widgets::make_text(*ctx_, row, desc_.note_font_, Panel::k_secondary)};
		ctx_->text(note).set_text(Widgets::elide(item.note_, desc_.note_font_, k_most_note));
		space -= ctx_->text(note).get_texture_width() + Panel::k_gap;
	}
	if(desc_.on_remove_) {
		const Handle cross{Panel::make_button(*ctx_, row, {.width_ = k_cross, .height_ = k_cross}, k_cross / 2.f, Panel::Style::Filled,
			Object::EventCallback::bind<&RowList::on_cross>(*this), tag)};
		Panel::make_icon(*ctx_, cross, "cross", k_cross_icon, Panel::k_primary);
		space -= k_cross + Panel::k_gap;
	}
	ctx_->text(Widgets::make_text(*ctx_, left, desc_.font_, Panel::k_primary)).set_text(Widgets::elide(item.text_, desc_.font_, space));
	if(has_detail)
		ctx_->text(Widgets::make_text(*ctx_, left, desc_.detail_font_, Panel::k_secondary)).set_text(Widgets::elide(item.detail_, desc_.detail_font_, space));
	return row;
}
