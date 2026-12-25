#include "app/views/inbox_view.hpp"

#include <chrono>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "app/attention.hpp"
#include "app/control.hpp"
#include "app/inbox.hpp"
#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "app/views/row_list.hpp"
#include "app/views/widgets.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

constexpr float k_row{52.f};
constexpr float k_most_rows{6.5f};
constexpr float k_message_height{40.f};
constexpr float k_clear_width{64.f};
constexpr float k_clear_height{32.f};
constexpr float k_top{Panel::k_padding + Panel::k_button + Panel::k_gap};

InboxView::Fonts fonts{};
Object::Context* context{};
Handle           root{}, content{};
RowList          list{};
void (*on_back)(){};
void (*on_leave)(){};

string format_age(system_clock::time_point time) {
	const auto age{floor<minutes>(system_clock::now() - time)};
	if(age < 1min)
		return "now";
	if(age < 1h)
		return format("{} min", age.count());
	if(age < 24h)
		return format("{} h", floor<hours>(age).count());
	return format("{} d", floor<days>(age).count());
}

void on_choose(size_t index) {
	const Inbox::Entry entry{Inbox::get_entries()[index]};
	Inbox::remove(entry.id_);
	if(entry.id_ == Notifications::k_own_id)
		Control::open_sign_in();
	else
		Attention::focus_app(entry.app_id_, entry.app_);
	on_leave();
}

void on_remove(size_t index) {
	Inbox::remove(Inbox::get_entries()[index].id_);
}

void build() {
	const float scroll{list.get_scroll()};
	list.stop();
	if(content)
		context->destroy(content);
	content = context->create_group(root, {.width_ = Panel::k_width, .height_ = InboxView::get_height()});

	const Handle header{context->create_group(content,
		{.x_ = Panel::k_padding, .y_ = Panel::k_padding, .width_ = Panel::k_content, .height_ = Panel::k_button})};
	context->set_layout(header, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween});
	const Handle left{Panel::make_box(*context, header, {.spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center})};
	Panel::make_back(*context, left, [](const Object::Event&) { on_back(); });
	context->text(Widgets::make_text(*context, left, fonts.title_, Panel::k_primary)).set_text("Notifications");

	const auto entries{Inbox::get_entries()};
	if(entries.empty()) {
		const Handle row{context->create_group(content,
			{.x_ = Panel::k_padding, .y_ = k_top, .width_ = Panel::k_content, .height_ = k_message_height})};
		context->set_layout(row, {.align_ = Object::Alignment::Center});
		context->text(Widgets::make_text(*context, row, fonts.body_, Panel::k_secondary)).set_text("Nothing new.");
		return;
	}
	const Handle clear{Panel::make_button(*context, header, {.width_ = k_clear_width, .height_ = k_clear_height}, k_clear_height / 2.f,
		Panel::Style::Filled, [](const Object::Event&) { Inbox::clear(); })};
	context->text(Widgets::make_text(*context, clear, fonts.body_, Panel::k_primary)).set_text("Clear");

	vector<RowList::Item> items{};
	for(const Inbox::Entry& e : entries) {
		const bool has_title{!e.title_.empty()};
		items.push_back({.icon_ = "bell_on",
			.text_      = has_title ? e.title_ : e.app_,
			.note_      = format_age(e.time_),
			.detail_    = e.body_.empty() && has_title ? e.app_ : e.body_,
			.picture_   = e.picture_});
	}
	list.start(*context, content,
		{.font_       = fonts.label_,
		 .note_font_  = fonts.caption_,
		 .detail_font_ = fonts.body_,
		 .x_          = Panel::k_padding,
		 .y_          = k_top,
		 .row_        = k_row,
		 .most_rows_  = k_most_rows,
		 .on_choose_  = on_choose,
		 .on_remove_  = on_remove},
		std::move(items), scroll);
}

}

namespace InboxView {

float get_height() {
	const size_t count{Inbox::get_entries().size()};
	return k_top + (count == 0 ? k_message_height : RowList::get_height(count, k_most_rows, k_row)) + Panel::k_padding;
}

void start(Object::Context& ctx, Handle page, const Fonts& arg_fonts, void (*arg_on_back)(), void (*arg_on_leave)()) {
	stop();
	context  = &ctx;
	root     = page;
	fonts    = arg_fonts;
	on_back  = arg_on_back;
	on_leave = arg_on_leave;
	ctx.set_layout(page, {.justify_ = Object::Justify::Center});
	build();
}

void refresh() {
	if(!content)
		return;
	build();
	StateManager::refresh_size();
	Island::request_redraw(true);
}

void stop() {
	if(!content)
		return;
	list.stop();
	context->destroy(exchange(content, {}));
	context->clear_layout(root);
	root = {};
}

}
