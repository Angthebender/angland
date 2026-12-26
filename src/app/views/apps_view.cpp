#include "app/views/apps_view.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <xkbcommon/xkbcommon-keysyms.h>

#include "app/calculator.hpp"
#include "app/island.hpp"
#include "app/launcher.hpp"
#include "app/state_manager.hpp"
#include "app/views/text_field.hpp"
#include "app/views/widgets.hpp"
#include "graphics/renderer.hpp"
#include "scene/animation.hpp"

using namespace std;
using Object::EventType;
using Object::Handle;

namespace {

constexpr size_t k_columns{5};
constexpr float  k_cell_width{Panel::k_content / static_cast<float>(k_columns)};
constexpr float  k_cell_height{80.f};
constexpr float  k_most_rows{4.4f}; // a part of a row says that there is more
constexpr float  k_icon{48.f};
constexpr float  k_icon_y{8.f};
constexpr float  k_name_y{k_icon_y + k_icon + 4.f};
constexpr float  k_name_width{k_cell_width - 4.f};
constexpr float  k_highlight_radius{Panel::k_inner_radius};
constexpr float  k_tile{40.f}; // stands in for an icon that nobody has
constexpr float  k_tile_radius{10.f};
constexpr float  k_message_height{24.f};
constexpr float  k_top{Panel::k_padding + TextField::k_height + Panel::k_gap};

struct Cell {
	Handle box_{}; // empty while it is out of sight
	Handle image_{};
	bool   has_icon_{};
};

Object::Context* context{};
AppsView::Fonts  fonts{};
Handle           content{};
Handle           viewport{};
Handle           strip{};
Handle           highlight{};
Handle           message{};
TextField        field{};
vector<Cell>     cells{};    // one for each program
vector<size_t>   results{};  // the programs shown, in their order
size_t           selected{}; // in `results`
float            scroll_y{};
string           hint{};
string           failure{};
void (*on_leave)(){};

float get_grid_height() {
	const float rows{static_cast<float>((results.size() + k_columns - 1) / k_columns)};
	return min(rows, k_most_rows) * k_cell_height;
}

float get_body_height() {
	if(!Launcher::is_ready())
		return k_most_rows * k_cell_height; // most likely, so the page does not jump
	return results.empty() ? k_message_height : get_grid_height();
}

Position get_place(size_t slot) {
	return {.x_ = static_cast<float>(slot % k_columns) * k_cell_width, .y_ = static_cast<float>(slot / k_columns) * k_cell_height};
}

void fade_in(Handle h, const Timing& timing) {
	context->set_opacity(h, 0.f);
	context->animate(Object::TAnimDesc{.h_ = h, .to_ = 1.f, .t_ = timing, .delay_ = 0.f, .p_ = Prop::Opacity});
}

// What Return would copy: the answer in grey, or the one that Tab has filled in.
string_view get_answer() {
	if(const auto at{hint.rfind(' ')}; at != string::npos)
		return string_view{hint}.substr(at + 1);
	const string_view text{field.get_text()};
	const auto        at{text.rfind("= ")};
	return at == string_view::npos ? string_view{} : text.substr(at + 2);
}

// "LibreOffice Calc" and "LibreOffice Writer" would both be cut to "LibreOffic…", so a first word that others share goes first.
string get_label(size_t index) {
	const auto        apps{Launcher::get_apps()};
	const string_view name{apps[index].name_};
	string            label{Widgets::elide(name, fonts.caption_, k_name_width)};
	const auto        space{name.find(' ')};
	if(label == name || space == string_view::npos)
		return label;
	const string_view first{name.substr(0, space)};
	const bool        is_shared{ranges::count_if(apps, [first](const Apps::App& app) {
        const string_view other{app.name_};
        return other.starts_with(first) && (other.size() == first.size() || other[first.size()] == ' ');
    }) > 1};
	return is_shared ? Widgets::elide(name.substr(space + 1), fonts.caption_, k_name_width) : label;
}

void on_cell(const Object::Event& e);

void show_icon(size_t index) {
	Cell&                 cell{cells[index]};
	const Launcher::Icon& icon{Launcher::get_icon(index)};
	if(!cell.box_ || cell.has_icon_ || (icon.pixels_.data_.empty() && !icon.is_missing_))
		return;
	cell.has_icon_ = true;
	if(icon.is_missing_) {
		const Handle tile{context->create_rect(cell.image_,
			{.frame_ = {(k_icon - k_tile) / 2.f, (k_icon - k_tile) / 2.f, k_tile, k_tile}, .color_ = Panel::k_fill_hover, .radius_ = k_tile_radius})};
		context->set_layout(tile, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
		// The first letter, however many bytes it has.
		const string& name{Launcher::get_apps()[index].name_};
		size_t        end{1};
		while(end < name.size() && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80)
			++end;
		context->text(Widgets::make_text(*context, tile, fonts.body_, Panel::k_primary)).set_text(string_view{name}.substr(0, end));
	} else {
		const Image::Pixels& px{icon.pixels_};
		const Handle         image{context->create_image(cell.image_, {.frame_ = {.width_ = k_icon, .height_ = k_icon}})};
		for(const Object::Axis axis : {Object::Axis::Horizontal, Object::Axis::Vertical})
			context->set_size_mode(image, axis, Object::SizeMode::Fixed);
		context->image(image).set_pixels(px.width_, px.height_, px.format_, px.data_, Renderer::get_text_scale());
	}
	fade_in(cell.image_, Timings::k_quick);
}

void make_cell(size_t index, const Position& place, bool should_fade) {
	Cell& cell{cells[index]};
	cell      = {};
	cell.box_ = context->create_rect(strip,
		{.frame_ = {place.x_, place.y_, k_cell_width, k_cell_height}, .color_ = Panel::k_clear, .radius_ = k_highlight_radius});
	context->set_tag(cell.box_, static_cast<uint32_t>(index));
	context->on(cell.box_,
		EventType::HoverEnter | EventType::HoverLeave | EventType::Press | EventType::Release | EventType::Click, on_cell);
	cell.image_ = context->create_group(cell.box_, {(k_cell_width - k_icon) / 2.f, k_icon_y, k_icon, k_icon});
	const Handle name{context->create_group(cell.box_, {0.f, k_name_y, k_cell_width, k_cell_height - k_name_y})};
	context->set_layout(name, {.justify_ = Object::Justify::Center});
	context->text(Widgets::make_text(*context, name, fonts.caption_, Panel::k_secondary)).set_text(
		get_label(index));
	Launcher::want_icon(index);
	show_icon(index);
	if(should_fade)
		fade_in(cell.box_, Timings::k_quick);
}

/// @brief Puts the programs where they belong and keeps only those that can be seen.
void place_cells(bool should_animate) {
	const float all{static_cast<float>((results.size() + k_columns - 1) / k_columns) * k_cell_height};
	const float visible{get_grid_height()};
	scroll_y = clamp(scroll_y, 0.f, max(0.f, all - visible));
	Widgets::move_to(*context, strip, Prop::Y, -scroll_y, should_animate);

	vector<bool> is_kept(cells.size());
	for(size_t slot{}; slot < results.size(); ++slot) {
		const Position place{get_place(slot)};
		const float    top{place.y_ - scroll_y};
		if(top + k_cell_height <= -k_cell_height || top >= visible + k_cell_height)
			continue;
		const size_t index{results[slot]};
		is_kept[index] = true;
		if(cells[index].box_) {
			Widgets::move_to(*context, cells[index].box_, Prop::X, place.x_, should_animate);
			Widgets::move_to(*context, cells[index].box_, Prop::Y, place.y_, should_animate);
		} else {
			make_cell(index, place, should_animate);
		}
	}
	for(size_t i{}; i < cells.size(); ++i)
		if(!is_kept[i] && cells[i].box_)
			context->destroy(exchange(cells[i], {}).box_);

	context->set_visible(highlight, !results.empty());
	const Position place{get_place(selected)};
	Widgets::move_to(*context, highlight, Prop::X, place.x_, should_animate);
	Widgets::move_to(*context, highlight, Prop::Y, place.y_, should_animate);
}

string get_message() {
	if(!failure.empty())
		return failure;
	if(!Launcher::is_ready() || !results.empty())
		return {};
	if(const string_view answer{get_answer()}; !answer.empty())
		return format("Return copies {}", answer);
	return Calculator::is_sum(field.get_text()) ? "Calculator" : "No apps found";
}

void refresh(bool should_animate) {
	const string_view text{field.get_text()};
	const string      answer{Calculator::get_answer(text)};
	hint = answer.empty() ? string{} : format("{}= {}", text.ends_with(' ') ? "" : " ", answer);
	field.set_hint(hint);
	results  = failure.empty() ? Launcher::find(text) : vector<size_t>{};
	selected = 0;
	scroll_y = 0.f;
	place_cells(should_animate);
	context->set_size(viewport, Panel::k_content, get_body_height() + (results.empty() ? 0.f : Panel::k_padding));
	context->text(message).set_text(Widgets::elide(get_message(), fonts.body_, Panel::k_content));
	StateManager::refresh_size();
	Island::request_redraw(true);
}

void on_change() {
	failure.clear();
	refresh(true);
}

void fail(string text) {
	failure = std::move(text);
	refresh(true);
}

void open_app(size_t index) {
	if(Launcher::start(index))
		on_leave();
	else
		fail(format("{} did not start", Launcher::get_apps()[index].name_));
}

void on_submit(string_view) {
	if(!results.empty())
		open_app(results[selected]);
	else if(const string answer{get_answer()}; !answer.empty()) {
		if(Launcher::copy(answer))
			on_leave();
		else
			fail("Install wl-clipboard to copy");
	}
}

void select(size_t slot) {
	selected = min(slot, results.size() - 1);
	const float top{get_place(selected).y_};
	const float room{get_grid_height() - k_cell_height};
	scroll_y = clamp(scroll_y, top - room, top);
	place_cells(true);
	Island::request_redraw(true);
}

bool on_key(const Object::KeyEvent& e) {
	const size_t last{results.empty() ? 0 : results.size() - 1};
	switch(e.keysym_) {
		case XKB_KEY_Tab:
		case XKB_KEY_ISO_Left_Tab:
			if(!hint.empty())
				field.set_text(string{field.get_text()} + hint);
			else if(!results.empty())
				select(e.keysym_ == XKB_KEY_ISO_Left_Tab || e.is_shift_ ? (selected == 0 ? last : selected - 1) : (selected == last ? 0 : selected + 1));
			return true;
		case XKB_KEY_Down:
		case XKB_KEY_KP_Down:
			// From a full row into one that ends sooner, it goes to the last.
			if(!results.empty() && selected / k_columns < last / k_columns)
				select(selected + k_columns);
			return true;
		case XKB_KEY_Up:
		case XKB_KEY_KP_Up:
			if(!results.empty() && selected >= k_columns)
				select(selected - k_columns);
			return true;
		case XKB_KEY_Left:
		case XKB_KEY_KP_Left:
			if(results.empty())
				return false; // moves in the text
			select(selected == 0 ? 0 : selected - 1);
			return true;
		case XKB_KEY_Right:
		case XKB_KEY_KP_Right:
			if(results.empty())
				return false;
			select(selected + 1);
			return true;
		default: return false;
	}
}

// Pointing at a program does not choose it: under a pointer that rests, results come and go while one types.
void on_cell(const Object::Event& e) {
	const auto grow = [&e](float scale) {
		context->animate(Object::SAnimDesc{.h_ = cells[e.tag_].image_, .to_ = scale, .s_ = Springs::k_press, .delay_ = 0.f, .p_ = Prop::Scale});
	};
	switch(e.type_) {
		case EventType::HoverEnter: grow(1.08f); break;
		case EventType::HoverLeave: grow(1.f); break;
		case EventType::Press: grow(.92f); break;
		case EventType::Release: grow(1.f); break;
		case EventType::Click: open_app(e.tag_); return;
		default: break;
	}
	Island::request_redraw(true);
}

void on_loaded() {
	if(!content)
		return;
	if(cells.size() != Launcher::get_apps().size()) {
		cells.assign(Launcher::get_apps().size(), {});
		refresh(false);
	}
	for(size_t i{}; i < cells.size(); ++i)
		show_icon(i);
	Island::request_redraw(true);
}

}

namespace AppsView {

float get_height() {
	return k_top + get_body_height() + Panel::k_padding;
}

void start(Object::Context& ctx, Handle page, const Fonts& arg_fonts, void (*arg_on_leave)()) {
	stop();
	context  = &ctx;
	fonts    = arg_fonts;
	on_leave = arg_on_leave;
	ctx.set_layout(page, {.justify_ = Object::Justify::Center});
	content = ctx.create_group(page, {.width_ = k_width, .height_ = get_height()});

	const Handle head{ctx.create_group(content,
		{.x_ = Panel::k_padding, .y_ = Panel::k_padding, .width_ = Panel::k_content, .height_ = TextField::k_height})};
	viewport = ctx.create_group(content, {Panel::k_padding, k_top, Panel::k_content, get_body_height()});
	ctx.set_clip(viewport, true);
	ctx.set_clickable(viewport, true); // a near miss does nothing, rather than close the page
	ctx.on(viewport, EventType::Scroll, [](const Object::Event& e) {
		scroll_y += e.dy_;
		place_cells(false);
		Island::request_redraw(true);
	});
	strip     = ctx.create_group(viewport, {.width_ = Panel::k_content, .height_ = 0.f});
	highlight = ctx.create_rect(strip,
		{.frame_ = {.width_ = k_cell_width, .height_ = k_cell_height}, .color_ = Panel::k_fill, .radius_ = k_highlight_radius});
	ctx.set_visible(highlight, false);
	const Handle line{ctx.create_group(content, {Panel::k_padding, k_top, Panel::k_content, k_message_height})};
	ctx.set_layout(line, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	message = Widgets::make_text(ctx, line, fonts.body_, Panel::k_secondary);

	field.start(ctx, head,
		{.font_        = fonts.body_,
			.placeholder_ = "Search or calculate",
			.width_       = Panel::k_content,
			.radius_      = TextField::k_height / 2.f,
			.on_submit_   = on_submit,
			.on_change_   = on_change,
			.on_key_      = on_key});
	Launcher::open(static_cast<int>(lround(k_icon * Renderer::get_text_scale())), on_loaded);
}

void stop() {
	if(!content)
		return;
	Launcher::close();
	field.stop();
	context->destroy(content);
	content = viewport = strip = highlight = message = {};
	cells.clear();
	results.clear();
	hint.clear();
	failure.clear();
	selected = 0;
	scroll_y = 0.f;
}

}
