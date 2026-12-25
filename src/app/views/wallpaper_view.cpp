#include "app/views/wallpaper_view.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "app/views/row_list.hpp"
#include "app/views/widgets.hpp"
#include "app/wallpapers.hpp"
#include "graphics/renderer.hpp"
#include "scene/animation.hpp"

using namespace std;
using Object::EventType;
using Object::Handle;

namespace {

constexpr size_t k_columns{2};
constexpr float  k_cell_width{(Panel::k_content - Panel::k_gap) / static_cast<float>(k_columns)};
constexpr float  k_cell_height{92.f}; // about 16:9
constexpr float  k_pitch{k_cell_height + Panel::k_gap};
constexpr float  k_most_rows{3.5f}; // half a row says that there is more
constexpr float  k_cell_radius{Panel::k_inner_radius};
constexpr float  k_ring{3.f}; // around the picture that is on the screens
constexpr float  k_badge{22.f};
constexpr float  k_badge_margin{8.f};
constexpr float  k_check{12.f};
constexpr float  k_message_height{40.f};
constexpr float  k_folder_height{32.f};
constexpr float  k_folder_icon{16.f};
constexpr float  k_most_folder{150.f};
constexpr float  k_use_width{64.f};
constexpr float  k_top{Panel::k_padding + Panel::k_button + Panel::k_gap};

struct Cell {
	Handle box_{}; // empty while it is out of sight
	Handle image_{};
	bool   has_thumb_{};
};

Object::Context*     context{};
WallpaperView::Fonts fonts{};
Handle               root{};
Handle               content{};
Handle               viewport{};
Handle               strip{};
Handle               ring{};
Handle               badge{};
vector<Cell>         cells{};
float                scroll_y{};
void (*on_back)(){};

// The other face of the page, to choose where the pictures come from.
bool              is_choosing{};
Wallpapers::Place place{};
RowList           list{};

size_t get_row_count() {
	return (Wallpapers::get_entries().size() + k_columns - 1) / k_columns;
}

float get_grid_height() {
	const auto rows{static_cast<float>(get_row_count())};
	return rows <= floor(k_most_rows) ? rows * k_pitch - Panel::k_gap : k_most_rows * k_pitch - Panel::k_gap * .5f;
}

Position get_place(size_t index) {
	return {.x_ = k_ring + static_cast<float>(index % k_columns) * (k_cell_width + Panel::k_gap),
		.y_      = k_ring + static_cast<float>(index / k_columns) * k_pitch};
}

void spring_to(Handle h, Prop p, float to, const Spring& spring) {
	context->animate(Object::SAnimDesc{.h_ = h, .to_ = to, .s_ = spring, .delay_ = 0.f, .p_ = p});
}

/// @brief Puts the ring and the check at the chosen picture. They appear there: on the way, the ring would show in the gaps as
/// the solid block it is.
void mark_current(bool should_animate) {
	const size_t current{Wallpapers::get_current()};
	const bool   is_known{current < Wallpapers::get_entries().size()};
	for(const Handle h : {ring, badge})
		context->set_visible(h, is_known);
	if(!is_known)
		return;
	// Behind a picture that is not there yet, or still fades in, the ring would show as the solid block it is.
	if(!cells[current].has_thumb_) {
		for(const Handle h : {ring, badge})
			context->set_opacity(h, 0.f);
	}
	const auto [x, y]{get_place(current)};
	const bool is_moved{context->get_frame(ring).x_ != x - k_ring || context->get_frame(ring).y_ != y - k_ring};
	context->set_pos(ring, x - k_ring, y - k_ring);
	context->set_pos(badge, x + k_cell_width - k_badge - k_badge_margin, y + k_cell_height - k_badge - k_badge_margin);
	if(!should_animate || !is_moved)
		return;
	for(const Handle h : {ring, badge}) {
		context->set_opacity(h, 0.f);
		context->animate(Object::TAnimDesc{.h_ = h, .to_ = 1.f, .t_ = Timings::k_quick, .delay_ = 0.f, .p_ = Prop::Opacity});
	}
	context->set_prop(badge, Prop::Scale, .5f);
	spring_to(badge, Prop::Scale, 1.f, Springs::k_press);
}

void on_cell(const Object::Event& e) {
	switch(e.type_) {
		case EventType::HoverEnter: spring_to(e.target_, Prop::Scale, 1.02f, Springs::k_press); break;
		case EventType::HoverLeave: spring_to(e.target_, Prop::Scale, 1.f, Springs::k_press); break;
		case EventType::Press: spring_to(e.target_, Prop::Scale, Panel::k_press_scale, Springs::k_press); break;
		case EventType::Release: spring_to(e.target_, Prop::Scale, 1.f, Springs::k_press); break;
		case EventType::Click:
			Wallpapers::choose(e.tag_);
			mark_current(true);
			break;
		default: break;
	}
	Island::request_redraw(true);
}

void show_thumb(size_t index) {
	Cell&                    cell{cells[index]};
	const Wallpapers::Entry& entry{Wallpapers::get_entries()[index]};
	if(!cell.box_ || cell.has_thumb_ || entry.thumb_.data_.empty())
		return;
	cell.has_thumb_ = true;
	const Image::Pixels& px{entry.thumb_};
	context->image(cell.image_).set_pixels(px.width_, px.height_, px.format_, px.data_, Renderer::get_text_scale());
	context->set_opacity(cell.image_, 0.f);
	context->animate(Object::TAnimDesc{
		.h_ = cell.image_, .to_ = 1.f, .t_ = Timings::k_content_in, .delay_ = 0.f, .p_ = Prop::Opacity});
	if(index != Wallpapers::get_current())
		return;
	for(const Handle h : {ring, badge}) {
		context->set_opacity(h, 0.f);
		context->animate(Object::TAnimDesc{
			.h_ = h, .to_ = 1.f, .t_ = Timings::k_quick, .delay_ = Timings::k_content_in.duration_, .p_ = Prop::Opacity});
	}
}

void make_cell(size_t index) {
	Cell& cell{cells[index]};
	const auto [x, y]{get_place(index)};
	cell      = {};
	cell.box_ = context->create_rect(strip,
		{.frame_ = {x, y, k_cell_width, k_cell_height}, .color_ = Panel::k_fill, .radius_ = k_cell_radius});
	context->set_tag(cell.box_, static_cast<uint32_t>(index));
	context->on(cell.box_,
		EventType::HoverEnter | EventType::HoverLeave | EventType::Press | EventType::Release | EventType::Click, on_cell);
	cell.image_ = context->create_image(cell.box_,
		{.frame_ = {.width_ = k_cell_width, .height_ = k_cell_height}, .radius_ = k_cell_radius});
	for(const Object::Axis axis : {Object::Axis::Horizontal, Object::Axis::Vertical})
		context->set_size_mode(cell.image_, axis, Object::SizeMode::Fixed);
	Wallpapers::want_thumb(index);
	show_thumb(index);
}

/// @brief Moves the rows and keeps only those that can be seen: a folder may hold any number of pictures.
void place_rows() {
	const float all{static_cast<float>(get_row_count()) * k_pitch - Panel::k_gap};
	const float visible{get_grid_height()};
	scroll_y = clamp(scroll_y, 0.f, max(0.f, all - visible));
	context->set_pos(strip, 0.f, -scroll_y);
	for(size_t i{}; i < cells.size(); ++i) {
		const float top{static_cast<float>(i / k_columns) * k_pitch - scroll_y};
		const bool  is_visible{top + k_cell_height > 0.f && top < visible + Panel::k_padding};
		if(is_visible && !cells[i].box_)
			make_cell(i);
		else if(!is_visible && cells[i].box_)
			context->destroy(exchange(cells[i].box_, {}));
	}
	context->move_to_front(badge);
}

void choose_folder();

void open_pictures();

Handle make_capsule(Handle parent, string_view text, Object::EventCallback on_click) {
	const Handle h{Panel::make_button(*context, parent, {.height_ = k_folder_height}, k_folder_height / 2.f, Panel::Style::Filled, on_click)};
	context->set_layout(h,
		{.padding_ = Object::Insets::xy(Panel::k_gap, 0.f), .spacing_ = 6.f, .align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	context->set_size_mode(h, Object::Axis::Horizontal, Object::SizeMode::Fit);
	Panel::make_icon(*context, h, "folder", k_folder_icon, Panel::k_primary);
	context->text(Widgets::make_text(*context, h, fonts.body_, Panel::k_primary)).set_text(text);
	return h;
}

void build_header() {
	const Handle header{context->create_group(content,
		{.x_ = Panel::k_padding, .y_ = Panel::k_padding, .width_ = Panel::k_content, .height_ = Panel::k_button})};
	context->set_layout(header, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween});
	const Handle left{Panel::make_box(*context, header, {.spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center})};
	Panel::make_back(*context, left, [](const Object::Event&) { on_back(); });
	context->text(Widgets::make_text(*context, left, fonts.title_, Panel::k_primary)).set_text("Wallpaper");
	make_capsule(header, Widgets::elide(Wallpapers::get_folder_name(), fonts.body_, k_most_folder),
		[](const Object::Event&) { choose_folder(); });
}

// ---- The folder -------------------------------------------------------------

bool has_parent() {
	return place.path_.size() > 1;
}

size_t get_place_count() {
	return place.folders_.size() + (has_parent() ? 1 : 0);
}

string get_parent() {
	const size_t slash{place.path_.find_last_of('/')};
	return slash == 0 || slash == string::npos ? "/" : place.path_.substr(0, slash);
}

void show_place(Wallpapers::Place next) {
	if(!content || !is_choosing)
		return;
	place = std::move(next);
	WallpaperView::refresh();
}

void on_folder(size_t index) {
	const bool is_up{has_parent() && index == 0};
	const size_t at{index - (has_parent() ? 1 : 0)};
	Wallpapers::browse(is_up ? get_parent() : (place.path_ == "/" ? "" : place.path_) + "/" + place.folders_[at].name_, show_place);
}

void choose_folder() {
	is_choosing = true;
	const string folder{Wallpapers::get_folder()};
	Wallpapers::close();
	cells.clear();
	place = {};
	Wallpapers::browse(folder, show_place);
}

void build_chooser() {
	const Handle header{context->create_group(content,
		{.x_ = Panel::k_padding, .y_ = Panel::k_padding, .width_ = Panel::k_content, .height_ = Panel::k_button})};
	context->set_layout(header, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween});
	const Handle left{Panel::make_box(*context, header, {.spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center})};
	Panel::make_back(*context, left, [](const Object::Event&) { open_pictures(); });
	context->text(Widgets::make_text(*context, left, fonts.title_, Panel::k_primary)).set_text(
		Widgets::elide(Wallpapers::shorten(place.path_), fonts.title_, Panel::k_content - Panel::k_button - k_use_width - 2.f * Panel::k_gap));
	const Handle use{Panel::make_button(*context, header, {.width_ = k_use_width, .height_ = k_folder_height}, k_folder_height / 2.f,
		Panel::Style::Filled, [](const Object::Event&) {
			Wallpapers::use_folder(place.path_);
			open_pictures();
		})};
	context->text(Widgets::make_text(*context, use, fonts.body_, Panel::k_primary)).set_text("Use");
	Panel::set_on(*context, use, place.pictures_ > 0, false);

	vector<RowList::Item> items{};
	const auto            count = [](size_t n) { return n == 0 ? string{} : n == 1 ? "1 picture"s : format("{} pictures", n); };
	if(has_parent())
		items.push_back({.icon_ = "chevron_up", .text_ = format("Up to {}", Wallpapers::shorten(get_parent())), .note_ = {}});
	for(const Wallpapers::Folder& f : place.folders_)
		items.push_back({.icon_ = "folder", .text_ = f.name_, .note_ = count(f.pictures_)});
	list.start(*context, content, {.font_ = fonts.body_, .note_font_ = fonts.caption_, .x_ = Panel::k_padding, .y_ = k_top, .on_choose_ = on_folder},
		std::move(items));
}

void build_message() {
	const Handle row{context->create_group(content,
		{.x_ = Panel::k_padding, .y_ = k_top, .width_ = Panel::k_content, .height_ = k_message_height})};
	context->set_layout(row, {.align_ = Object::Alignment::Center});
	string_view text{};
	switch(Wallpapers::get_status()) {
		case Wallpapers::Status::Loading: break; // over before one could read it
		case Wallpapers::Status::Empty: text = "No pictures here. Choose another folder above."; break;
		case Wallpapers::Status::NoTool: text = "Install awww to change the wallpaper from here."; break;
		case Wallpapers::Status::Ready: return;
	}
	context->text(Widgets::make_text(*context, row, fonts.body_, Panel::k_secondary)).set_text(text);
}

void build_grid() {
	// The ring reaches past the pictures, so the viewport does too.
	viewport = context->create_group(content,
		{.x_ = Panel::k_padding - k_ring, .y_ = k_top - k_ring, .width_ = Panel::k_content + 2.f * k_ring,
			.height_ = get_grid_height() + k_ring + Panel::k_padding});
	context->set_clip(viewport, true);
	context->set_clickable(viewport, true); // between the pictures a click does nothing, rather than close the page
	context->on(viewport, EventType::Scroll, [](const Object::Event& e) {
		scroll_y += e.dy_;
		place_rows();
		Island::request_redraw(true);
	});
	strip = context->create_group(viewport, {.width_ = Panel::k_content + 2.f * k_ring, .height_ = 0.f});
	ring  = context->create_rect(strip,
		{.frame_  = {.width_ = k_cell_width + 2.f * k_ring, .height_ = k_cell_height + 2.f * k_ring},
		 .color_  = Panel::k_accent,
		 .radius_ = k_cell_radius + k_ring});
	badge = context->create_rect(strip,
		{.frame_ = {.width_ = k_badge, .height_ = k_badge}, .color_ = Panel::k_accent, .radius_ = k_badge / 2.f});
	context->set_layout(badge, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	Panel::make_icon(*context, badge, "check", k_check, Color::k_white);
	cells.assign(Wallpapers::get_entries().size(), {});
	// The page opens on what is on the screens.
	if(const size_t current{Wallpapers::get_current()}; current < cells.size())
		scroll_y = (static_cast<float>(current / k_columns) - 1.f) * k_pitch;
	place_rows();
	mark_current(false);
}

void build() {
	list.stop();
	if(content)
		context->destroy(content);
	content = context->create_group(root, {.width_ = Panel::k_width, .height_ = WallpaperView::get_height()});
	if(is_choosing) {
		build_chooser();
		return;
	}
	build_header();
	if(Wallpapers::get_status() == Wallpapers::Status::Ready)
		build_grid();
	else
		build_message();
}

void on_change() {
	if(!content || is_choosing)
		return;
	if(Wallpapers::get_status() == Wallpapers::Status::Ready && !cells.empty()) {
		for(size_t i{}; i < cells.size(); ++i)
			show_thumb(i);
	} else {
		build();
		StateManager::refresh_size();
	}
	Island::request_redraw(true);
}

void open_pictures() {
	is_choosing     = false;
	viewport        = strip = ring = badge = {};
	scroll_y        = 0.f;
	const float scale{Renderer::get_text_scale()};
	Wallpapers::open(static_cast<int>(lround(k_cell_width * scale)), static_cast<int>(lround(k_cell_height * scale)), on_change);
}

}

namespace WallpaperView {

void refresh() {
	build();
	StateManager::refresh_size();
	Island::request_redraw(true);
}

float get_height() {
	if(is_choosing)
		return k_top + RowList::get_height(get_place_count()) + Panel::k_padding;
	const bool has_grid{Wallpapers::get_status() == Wallpapers::Status::Ready};
	return k_top + (has_grid ? get_grid_height() : k_message_height) + Panel::k_padding;
}

void start(Object::Context& ctx, Handle page, const Fonts& arg_fonts, void (*arg_on_back)()) {
	stop();
	context = &ctx;
	root    = page;
	fonts   = arg_fonts;
	on_back = arg_on_back;
	ctx.set_layout(page, {.justify_ = Object::Justify::Center});
	open_pictures();
	build();
}

void stop() {
	if(!content)
		return;
	Wallpapers::close();
	list.stop();
	is_choosing = false;
	place       = {};
	context->destroy(content);
	content = viewport = strip = ring = badge = root = {};
	cells.clear();
	scroll_y = 0.f;
}

}
