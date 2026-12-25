#include "app/views/activity_view.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "app/API.hpp"
#include "app/activity.hpp"
#include "app/island.hpp"
#include "app/settings.hpp"
#include "app/views/widgets.hpp"
#include "backend/timer.hpp"
#include "graphics/renderer.hpp"

using namespace std;
using namespace std::chrono;
using Object::EventType;
using Object::Handle;
using SysInfo::Program;

namespace {

constexpr float  k_tile_width{(Panel::k_content - Panel::k_gap) / 2.f};
constexpr float  k_tile_height{66.f};
constexpr float  k_tile_radius{18.f};
constexpr float  k_tile_padding{12.f};
constexpr float  k_bar{6.f};
constexpr float  k_heads{18.f};
constexpr float  k_row{36.f};
constexpr float  k_row_radius{12.f};
constexpr float  k_inset{8.f};
constexpr float  k_icon{24.f};
constexpr float  k_glyph{18.f};
constexpr float  k_cpu_column{52.f};
constexpr float  k_memory_column{68.f};
constexpr float  k_unit_width{56.f};
constexpr float  k_unit_height{32.f};
constexpr float  k_quit_width{60.f};
constexpr float  k_quit_height{26.f};
constexpr float  k_name_width{Panel::k_content - 2.f * k_inset - k_icon - k_cpu_column - k_memory_column - 3.f * Panel::k_gap_small};
constexpr size_t k_rows{7};
constexpr float  k_tiles_y{Panel::k_padding + Panel::k_button + Panel::k_gap};
constexpr float  k_list_y{k_tiles_y + k_tile_height + Panel::k_gap + k_heads};
constexpr auto   k_quit_time{4s}; // how long a row offers to quit

static_assert(k_list_y + static_cast<float>(k_rows) * k_row + Panel::k_padding == ActivityView::k_height);

struct Label {
	Handle     h_{};
	string     shown_{};
	FontHandle font_{};
};

struct Tile {
	Handle box_{}, bar_{}, arrow_{}; // the arrow marks what the list is sorted by
	Label  value_{};
	float  width_{};
};

/// @brief A place in the list; what it shows changes, the place does not, so nothing jumps under the pointer.
struct Row {
	Handle box_{}, icon_{}, numbers_{}, quit_{};
	Label  name_{}, cpu_{}, memory_{};
	string program_{};
	bool   has_icon_{};
};

ActivityView::Fonts fonts{};
Object::Context*    context{};
Handle              root{}, content{}, list{};
Label               unit{};
Tile                cpu{}, memory{};
array<Row, k_rows>  rows{};
vector<string>      order{}; // the programs from the top; stays as it is while the pointer is on the list
bool                is_by_memory{true};
size_t              first{};
float               scrolled{}; // less than a row
string              asked{};    // the program whose row offers to quit it
Timer::EventHandle  asked_timer{};
void (*on_back)(){};

const vector<Program>& get_programs() {
	return ActivityMonitor::get_activity().programs_;
}

const Program* find(const string& name) {
	const auto it{ranges::find(get_programs(), name, &Program::name_)};
	return it == get_programs().end() ? nullptr : &*it;
}

void write(Label& label, string text, float space = 1000.f) {
	text = Widgets::elide(text, label.font_, space);
	if(text == label.shown_)
		return;
	label.shown_ = std::move(text);
	context->text(label.h_).set_text(label.shown_);
}

Label make_label(Handle parent, FontHandle font, const Color& color) {
	return {.h_ = Widgets::make_text(*context, parent, font, color), .font_ = font};
}

string format_share(float share) {
	return share < 9.95f ? format("{:.1f}%", share) : format("{:.0f}%", share);
}

string format_memory(uint64_t bytes) {
	const uint64_t total{ActivityMonitor::get_activity().memory_.total_};
	if(!Settings::get_settings().is_memory_in_bytes_ && total > 0)
		return format_share(static_cast<float>(bytes) * 100.f / static_cast<float>(total));
	return SysInfo::Usage::format_bytes(bytes);
}

bool is_pointed_at() {
	const Handle hovered{context->get_hovered()};
	return ranges::any_of(rows, [hovered](const Row& r) { return hovered && (r.box_ == hovered || r.quit_ == hovered); });
}

void sort_programs() {
	const auto& programs{get_programs()};
	if(is_pointed_at()) {
		// Only what ended leaves, and what is new waits below.
		erase_if(order, [](const string& name) { return !find(name); });
		for(const Program& p : programs)
			if(!ranges::contains(order, p.name_))
				order.push_back(p.name_);
		return;
	}
	vector<const Program*> sorted{};
	for(const Program& p : programs)
		sorted.push_back(&p);
	ranges::stable_sort(sorted, [](const Program* a, const Program* b) {
		if(is_by_memory || a->cpu_ == b->cpu_)
			return a->memory_ > b->memory_;
		return a->cpu_ > b->cpu_;
	});
	order.clear();
	for(const Program* const p : sorted)
		order.push_back(p->name_);
}

void show_icon(Row& row, const ActivityMonitor::Look& look) {
	if(look.icon_) {
		const Image::Pixels& px{*look.icon_};
		context->image(row.icon_).set_pixels(px.width_, px.height_, px.format_, px.data_, Renderer::get_text_scale()).set_tint(Color::k_white);
		context->set_size(row.icon_, k_icon, k_icon);
	} else if(row.has_icon_ || row.program_.empty()) {
		Panel::upload(*context, row.icon_, "custom-icons/window", k_glyph);
		context->image(row.icon_).set_tint(Panel::k_secondary);
		context->set_size(row.icon_, k_glyph, k_glyph);
	}
	row.has_icon_ = static_cast<bool>(look.icon_);
}

void show_rows() {
	first = min(first, order.size() > k_rows ? order.size() - k_rows : 0);
	for(size_t i{}; i < k_rows; ++i) {
		Row&                 row{rows[i]};
		const Program* const program{first + i < order.size() ? find(order[first + i]) : nullptr};
		context->set_visible(row.box_, program != nullptr);
		if(!program)
			continue;
		if(row.program_ != program->name_) {
			const auto& look{ActivityMonitor::get_look(program->name_)};
			show_icon(row, look);
			row.program_ = program->name_;
			write(row.name_, look.name_.empty() ? program->name_ : look.name_, k_name_width);
		}
		const bool is_asked{!asked.empty() && asked == program->name_};
		context->set_visible(row.quit_, is_asked);
		context->set_visible(row.numbers_, !is_asked);
		write(row.cpu_, format_share(program->cpu_));
		write(row.memory_, format_memory(program->memory_));
	}
}

void show_tile(Tile& tile, string text, float share) {
	write(tile.value_, std::move(text));
	const float width{round(max(clamp(share, 0.f, 1.f) * (k_tile_width - 2.f * k_tile_padding), k_bar))};
	if(exchange(tile.width_, width) == width)
		return;
	context->animate(Object::SAnimDesc{.h_ = tile.bar_,
		.to_ = width,
		.s_ = Springs::k_expand, .delay_ = 0.f, .p_ = Prop::W});
}

void show_all() {
	const SysInfo::Activity& now{ActivityMonitor::get_activity()};
	const bool               is_in_bytes{Settings::get_settings().is_memory_in_bytes_};
	write(unit, is_in_bytes ? "GB" : "%");
	show_tile(cpu, now.cpu_ ? format("{:.0f}%", *now.cpu_) : "--", now.cpu_.value_or(0.f) / 100.f);
	const auto [used, total]{now.memory_};
	if(total > 0)
		show_tile(memory,
			is_in_bytes ? format("{} of {}", SysInfo::Usage::format_bytes(used), SysInfo::Usage::format_bytes(total))
						: format("{:.0f}%", static_cast<float>(used) * 100.f / static_cast<float>(total)),
			static_cast<float>(used) / static_cast<float>(total));
	sort_programs();
	show_rows();
	Island::request_redraw(true);
}

void show_order() {
	for(const auto& [tile, is_on] : {pair{&cpu, !is_by_memory}, pair{&memory, is_by_memory}})
		context->set_visible(tile->arrow_, is_on);
}

void on_tile(const Object::Event& e) {
	is_by_memory = e.tag_ != 0;
	first        = 0;
	show_order();
	show_all();
}

void on_scroll(const Object::Event& e) {
	scrolled += e.dy_;
	const auto steps{static_cast<int>(scrolled / k_row)};
	scrolled -= static_cast<float>(steps) * k_row;
	const int most{max(0, static_cast<int>(order.size()) - static_cast<int>(k_rows))};
	const int next{clamp(static_cast<int>(first) + steps, 0, most)};
	if(next == static_cast<int>(first))
		return;
	first = static_cast<size_t>(next);
	show_rows();
	Island::request_redraw(true);
}

void ask(const string& program) {
	Api::cancel_event(asked_timer);
	asked_timer = {};
	asked       = program;
	if(!asked.empty())
		asked_timer = Api::push_event(duration_cast<microseconds>(k_quit_time), [] { ask({}); }, 0.f);
	show_rows();
	Island::request_redraw(true);
}

void on_row(const Object::Event& e) {
	const string         name{rows[e.tag_].program_};
	const Program* const program{find(name)};
	ask(program && program->can_quit_ && asked != name ? name : string{});
}

void on_quit(const Object::Event& e) {
	if(const Program* const program{find(rows[e.tag_].program_)})
		SysInfo::quit(*program);
	ask({});
}

Tile make_tile(Handle row, string_view name, uint32_t tag) {
	Tile tile{};
	tile.box_ = Panel::make_button(
		*context, row, {.width_ = k_tile_width, .height_ = k_tile_height}, k_tile_radius, Panel::Style::Filled, on_tile, tag);
	context->clear_layout(tile.box_);
	const Handle caption{Widgets::make_text(*context, tile.box_, fonts.caption_, Panel::k_secondary)};
	context->text(caption).set_text(name);
	context->set_pos(caption, k_tile_padding, k_tile_padding - 3.f);
	tile.value_ = make_label(tile.box_, fonts.label_, Panel::k_primary);
	context->set_pos(tile.value_.h_, k_tile_padding, k_tile_padding + 13.f);
	tile.arrow_ = Panel::make_icon(*context, tile.box_, "chevron_down", Panel::k_chevron, Panel::k_secondary);
	context->set_pos(tile.arrow_, k_tile_width - k_tile_padding - Panel::k_chevron, k_tile_padding - 2.f);
	const Frame track{.x_ = k_tile_padding, .y_ = k_tile_height - k_tile_padding - k_bar, .width_ = k_tile_width - 2.f * k_tile_padding, .height_ = k_bar};
	context->create_rect(tile.box_, {.frame_ = track, .color_ = Panel::k_fill_hover, .radius_ = k_bar / 2.f});
	tile.bar_ = context->create_rect(tile.box_,
		{.frame_ = {.x_ = track.x_, .y_ = track.y_, .width_ = k_bar, .height_ = k_bar}, .color_ = Panel::k_primary, .radius_ = k_bar / 2.f});
	return tile;
}

/// @brief Creates the two columns at the right end of a row, each with its text at its right.
array<Handle, 2> make_columns(Handle parent) {
	array<Handle, 2> out{};
	for(size_t i{}; i < out.size(); ++i) {
		out[i] = context->create_group(parent, {.width_ = i == 0 ? k_cpu_column : k_memory_column, .height_ = k_heads});
		context->set_layout(out[i], {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::End});
	}
	return out;
}

void make_row(size_t index) {
	Row&       row{rows[index]};
	const auto tag{static_cast<uint32_t>(index)};
	row.box_ = Panel::make_button(*context, list,
		{.y_ = static_cast<float>(index) * k_row, .width_ = Panel::k_content, .height_ = k_row}, k_row_radius, Panel::Style::Plain, on_row, tag);
	context->set_layout(row.box_,
		{.padding_ = Object::Insets::xy(k_inset, 0.f), .spacing_ = Panel::k_gap_small, .align_ = Object::Alignment::Center});
	const Handle cell{context->create_group(row.box_, {.width_ = k_icon, .height_ = k_icon})};
	context->set_layout(cell, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	row.icon_ = Panel::make_image(*context, cell, k_glyph);
	const Handle left{Panel::make_box(*context, row.box_, {})};
	context->set_size_mode(left, Object::Axis::Horizontal, Object::SizeMode::Grow);
	row.name_    = make_label(left, fonts.body_, Panel::k_primary);
	row.numbers_ = Panel::make_box(*context, row.box_, {.spacing_ = Panel::k_gap_small});
	const auto columns{make_columns(row.numbers_)};
	row.cpu_    = make_label(columns[0], fonts.body_, Panel::k_secondary);
	row.memory_ = make_label(columns[1], fonts.body_, Panel::k_secondary);
	row.quit_   = Panel::make_button(
        *context, row.box_, {.width_ = k_quit_width, .height_ = k_quit_height}, k_quit_height / 2.f, Panel::Style::Filled, on_quit, tag);
	context->text(Widgets::make_text(*context, row.quit_, fonts.body_, Panel::k_red)).set_text("Quit");
	context->set_visible(row.quit_, false);
	context->set_visible(row.box_, false);
}

void on_unit(const Object::Event&) {
	const bool is_in_bytes{!Settings::get_settings().is_memory_in_bytes_};
	ActivityMonitor::set_memory_in_bytes(is_in_bytes);
	show_all();
}

}

namespace ActivityView {

void start(Object::Context& ctx, Handle page, const Fonts& arg_fonts, void (*arg_on_back)()) {
	stop();
	context = &ctx;
	root    = page;
	fonts   = arg_fonts;
	on_back = arg_on_back;
	ctx.set_layout(page, {.justify_ = Object::Justify::Center});
	content = ctx.create_group(page, {.width_ = k_width, .height_ = k_height});
	ctx.set_clickable(content, true); // a near miss does nothing, rather than close the page

	const Handle header{ctx.create_group(content,
		{.x_ = Panel::k_padding, .y_ = Panel::k_padding, .width_ = Panel::k_content, .height_ = Panel::k_button})};
	ctx.set_layout(header, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween});
	const Handle left{Panel::make_box(ctx, header, {.spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center})};
	Panel::make_back(ctx, left, [](const Object::Event&) { on_back(); });
	ctx.text(Widgets::make_text(ctx, left, fonts.title_, Panel::k_primary)).set_text("Activity");
	unit = make_label(Panel::make_button(ctx, header, {.width_ = k_unit_width, .height_ = k_unit_height}, k_unit_height / 2.f, Panel::Style::Filled, on_unit),
		fonts.body_, Panel::k_primary);

	const Handle tiles{ctx.create_group(content,
		{.x_ = Panel::k_padding, .y_ = k_tiles_y, .width_ = Panel::k_content, .height_ = k_tile_height})};
	ctx.set_layout(tiles, {.spacing_ = Panel::k_gap});
	cpu    = make_tile(tiles, "CPU", 0);
	memory = make_tile(tiles, "Memory", 1);
	show_order();

	const Handle heads{ctx.create_group(content,
		{.x_ = Panel::k_padding, .y_ = k_list_y - k_heads - 2.f, .width_ = Panel::k_content, .height_ = k_heads})};
	ctx.set_layout(heads,
		{.padding_ = Object::Insets::xy(k_inset, 0.f), .spacing_ = Panel::k_gap_small, .align_ = Object::Alignment::Center, .justify_ = Object::Justify::End});
	const auto columns{make_columns(heads)};
	ctx.text(Widgets::make_text(ctx, columns[0], fonts.caption_, Panel::k_tertiary)).set_text("CPU");
	ctx.text(Widgets::make_text(ctx, columns[1], fonts.caption_, Panel::k_tertiary)).set_text("Memory");

	list = ctx.create_group(content,
		{.x_ = Panel::k_padding, .y_ = k_list_y, .width_ = Panel::k_content, .height_ = static_cast<float>(k_rows) * k_row});
	ctx.set_clickable(list, true);
	ctx.on(list, EventType::Scroll, on_scroll);
	for(size_t i{}; i < k_rows; ++i)
		make_row(i);
	show_all();
	ActivityMonitor::start(show_all);
}

void stop() {
	if(!content)
		return;
	ActivityMonitor::stop();
	Api::cancel_event(asked_timer);
	asked_timer = {};
	context->destroy(exchange(content, {}));
	context->clear_layout(root);
	root = list = {};
	unit = {};
	cpu = memory = {};
	rows     = {};
	first    = 0;
	scrolled = 0.f;
	asked.clear();
	vector<string>{}.swap(order);
}

}
