#include "cc_bt.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "text_field.hpp"
#include "widgets.hpp"
#include "app/API.hpp"
#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "backend/bluetooth/bluetooth.hpp"
#include "utils/memory.hpp"

using namespace std;
using namespace std::chrono_literals;
using Bluetooth::Ask;
using Object::Handle;

namespace {

constexpr float k_most_height{420.f};
constexpr float k_note_height{168.f};
constexpr float k_spacing{8.f};
constexpr float k_top{Panel::k_padding + Panel::k_button + k_spacing}; // where the header ends

constexpr float k_slot{36.f};
constexpr float k_disc{28.f};
constexpr float k_icon{18.f};
constexpr float k_mark{16.f};
constexpr float k_row_h{40.f};
constexpr float k_row_radius{12.f};
constexpr float k_row_end{6.f};
constexpr float k_label_h{24.f};
constexpr float k_more{26.f}; // opens the details of a row
constexpr float k_gone{.4f};  // opacity of a device that went away under the pointer
constexpr float k_half{(Panel::k_content - Panel::k_gap_small) / 2.f};
constexpr int   k_code_font{30};

constexpr size_t k_mine{10};
constexpr size_t k_others{14};
constexpr size_t k_max_pin{16};
constexpr size_t k_passkey{6};
constexpr auto   k_settle{400ms}; // the second click of two must not hit what took the place of the first one's target

struct Row {
	Handle                    box{}, disc{}, icon{}, name{}, note{}, more{};
	string                    address{};
	optional<Bluetooth::Kind> kind{};
};

struct Nodes {
	Handle content_{};
	Handle track_{};
	Handle viewport_{}, list_{}, mine_{}, others_{}, scan_icon_{}, scan_text_{}, hint_{}, rest_{};
	Handle details_{}, details_name_{}, details_text_{}, forget_label_{}, use_label_{};
	Handle prompt_{}, prompt_title_{}, code_{}, code_typed_{}, code_left_{}, field_box_{}, prompt_text_{}, yes_label_{};

	Panel::Note note_{};

	array<Row, k_mine>   mine_rows_{};
	array<Row, k_others> other_rows_{};
};

ControlCenter::Fonts fonts{};
Object::Context*     context{};
Handle               root{};
Nodes                n{};
FontHandle           code_font{};
TextField            field{};
optional<bool>       shown_on{};
Ask                  shown_ask{};
string               details_address{}; // device the details are of; empty while they are closed
bool                 is_sure{};         // the next click on Forget does it
bool                 is_order_held{};   // the pointer is on the list, so the rows stay where they are
bool                 has_scanned{};
size_t               used_mine{}, used_others{};
float                scroll_y{};
float                height{300.f};

chrono::steady_clock::time_point changed_at{}; // the list and the questions took turns

void (*on_back)(){};

using Utils::release;

Handle make_label(Handle parent, string_view text) {
	const Handle h{Widgets::make_text(*context, parent, fonts.caption_font, Panel::k_secondary)};
	context->text(h).set_text(text);
	return h;
}

string_view kind_icon(Bluetooth::Kind kind) {
	switch(kind) {
		case Bluetooth::Kind::Other:
			return "bt_on";
		case Bluetooth::Kind::Headphones:
			return "headphones";
		case Bluetooth::Kind::Speaker:
			return "speaker";
		case Bluetooth::Kind::Keyboard:
			return "keyboard";
		case Bluetooth::Kind::Mouse:
			return "mouse";
		case Bluetooth::Kind::Gamepad:
			return "gamepad";
		case Bluetooth::Kind::Phone:
			return "phone";
		case Bluetooth::Kind::Computer:
			return "computer";
	}
	return "bt_on";
}

string_view describe(Bluetooth::Error e) {
	switch(e) {
		case Bluetooth::Error::None:
			return {};
		case Bluetooth::Error::Denied:
			return "Not allowed for this user";
		case Bluetooth::Error::Blocked:
			return "A switch or a key on this computer turned it off.";
		case Bluetooth::Error::AuthFailed:
			return "Could not pair";
		case Bluetooth::Error::NotFound:
			return "Not in range";
		case Bluetooth::Error::Busy:
			return "Another one is pairing";
		case Bluetooth::Error::Failed:
			return "Could not connect";
	}
	return {};
}

string_view describe_work(const Bluetooth::Device& d) {
	return d.is_connected ? "Disconnecting…" : d.is_paired ? "Connecting…" : "Pairing…";
}

string describe(const Bluetooth::Device& d) {
	if(d.is_busy)
		return string{describe_work(d)};
	if(d.address == Bluetooth::get_error_address())
		return string{describe(Bluetooth::get_error())};
	if(d.is_connected)
		return d.battery >= 0 ? format("{} %", d.battery) : "Connected";
	return {};
}

const Bluetooth::Device* find_device(string_view address) {
	const auto devices{Bluetooth::get_devices()};
	const auto it{ranges::find(devices, address, &Bluetooth::Device::address)};
	return it == devices.end() ? nullptr : &*it;
}

bool is_on() {
	return Bluetooth::get_state().status == Bluetooth::Status::On;
}

bool is_list_shown() {
	return is_on() && details_address.empty() && shown_ask == Ask::None;
}

void set_track(bool is_on) {
	if(shown_on == is_on)
		return;
	Panel::set_switch(*context, n.track_, is_on, shown_on.has_value());
	shown_on = is_on;
}

void apply_scroll() {
	const float list{context->get_frame(n.list_).height_};
	scroll_y = clamp(scroll_y, 0.f, max(0.f, list - context->get_frame(n.viewport_).height_));
	context->set_pos(n.list_, 0.f, -scroll_y);
}

void on_scroll(const Object::Event& e) {
	scroll_y += e.dy_;
	apply_scroll();
	Island::request_redraw(true);
}

/// @brief Makes the panel as high as what it shows.
void fit() {
	context->layout();
	float body{k_note_height - k_top};
	if(is_list_shown()) {
		body = min(context->get_frame(n.list_).height_, k_most_height - k_top);
		context->set_size(n.viewport_, Panel::k_content, body);
		apply_scroll();
	} else if(const Handle h{shown_ask != Ask::None ? n.prompt_ : n.details_}; is_on()) {
		body = context->get_frame(h).height_ + Panel::k_padding;
	}
	if(Bluetooth::get_state().is_loading || exchange(height, k_top + body) == k_top + body || Island::get_state() != StateType::Bluetooth)
		return;
	StateManager::refresh_size();
}

bool is_pointer_on_list() {
	for(Handle h{context->get_hovered()}; h; h = context->parent(h))
		if(h == n.viewport_)
			return true;
	return false;
}

void fill(Row& r, const Bluetooth::Device& d) {
	r.address = d.address;
	const string note{describe(d)};
	const bool   has_failed{!d.is_busy && d.address == Bluetooth::get_error_address()};
	context->text(r.note).set_text(note).set_color(has_failed ? Panel::k_red : Panel::k_secondary);
	const float taken{k_slot + k_more + k_row_end + 3.f * Panel::k_gap_small + (note.empty() ? 0.f : context->text(r.note).get_texture_width())};
	context->text(r.name).set_text(Widgets::elide(d.name, fonts.label_font, Panel::k_content - taken));
	if(r.kind != d.kind) {
		r.kind = d.kind;
		Panel::upload(*context, r.icon, format("glyph-icons/{}", kind_icon(d.kind)), k_icon);
	}
	context->rect(r.disc).set_color(d.is_connected ? Panel::k_accent : Panel::k_fill);
	context->set_opacity(r.more, d.is_paired ? 1.f : 0.f); // it keeps its place, so that the notes stand in line
	context->set_clickable(r.more, d.is_paired);
	context->set_hoverable(r.more, d.is_paired);
	context->set_opacity(r.box, 1.f);
	context->set_visible(r.box, true);
}

// Under the pointer every row stays where it is; one that went away fades.
void hold(span<Row> rows) {
	for(Row& r : rows)
		if(const Bluetooth::Device* const d{find_device(r.address)})
			fill(r, *d);
		else
			context->set_opacity(r.box, k_gone);
}

bool has_row(string_view address) {
	return ranges::contains(span{n.mine_rows_}.first(used_mine), address, &Row::address) ||
		ranges::contains(span{n.other_rows_}.first(used_others), address, &Row::address);
}

void clear_from(span<Row> rows, size_t first) {
	for(Row& r : rows.subspan(first)) {
		context->set_visible(r.box, false);
		release(r.address);
	}
}

void update_rows() {
	is_order_held = used_mine + used_others > 0 && is_list_shown() && is_pointer_on_list();
	if(is_order_held) {
		hold(span{n.mine_rows_}.first(used_mine));
		hold(span{n.other_rows_}.first(used_others));
	} else {
		used_mine = used_others = 0;
	}
	size_t left_out{};
	for(const Bluetooth::Device& d : is_on() ? Bluetooth::get_devices() : span<const Bluetooth::Device>{}) {
		if(is_order_held && (d.is_paired || has_row(d.address)))
			continue; // new ones come last, and one that is ours by now moves up later
		if(d.is_paired && used_mine < k_mine)
			fill(n.mine_rows_[used_mine++], d);
		else if(!d.is_paired && used_others < k_others)
			fill(n.other_rows_[used_others++], d);
		else
			++left_out;
	}
	clear_from(n.mine_rows_, used_mine);
	clear_from(n.other_rows_, used_others);
	const bool is_scanning{Bluetooth::get_state().is_scanning};
	context->set_visible(n.mine_, used_mine > 0);
	context->set_visible(n.scan_icon_, !is_scanning);
	context->set_visible(n.scan_text_, is_scanning);
	context->set_visible(n.hint_, used_others == 0);
	context->set_visible(n.rest_, left_out > 0);
	if(left_out > 0)
		context->text(n.rest_).set_text(format("{} more", left_out));
	context->set_visible(n.viewport_, is_list_shown());
}

/// @brief Says in the middle of the page why there is no list.
void update_note(const Bluetooth::State& st) {
	string_view title{};
	string_view text{};
	if(st.is_loading || st.status == Bluetooth::Status::On) {
	} else if(!st.has_service) {
		title = "Bluetooth Is Not Available";
		text  = "BlueZ is not running on this computer.";
	} else if(st.status == Bluetooth::Status::Unavailable) {
		title = "No Bluetooth Adapter";
		text  = "Once you plug one in, it shows up here.";
	} else if(st.is_switching) {
		title = "Turning On…";
	} else {
		title = "Bluetooth Is Off";
		text  = Bluetooth::get_error() == Bluetooth::Error::None ? "Turn it on to use headphones, keyboards and more."
			: Bluetooth::get_error() == Bluetooth::Error::Failed ? "It could not be turned on."
																 : describe(Bluetooth::get_error());
	}
	Panel::set_note(*context, n.note_, title, text);
}

void close_details() {
	release(details_address);
	is_sure = false;
}

void update_details() {
	const Bluetooth::Device* const d{details_address.empty() ? nullptr : find_device(details_address)};
	if(!d || !is_on() || (!d->is_paired && !d->is_busy)) // forgotten, or it did not pair
		close_details();
	const bool is_shown{!details_address.empty() && shown_ask == Ask::None};
	context->set_visible(n.details_, is_shown);
	if(!is_shown)
		return;
	const string note{describe(*d)};
	const bool   has_battery{d->is_connected && !d->is_busy && d->battery >= 0};
	context->text(n.details_name_).set_text(Widgets::elide(d->name, fonts.major_font, Panel::k_content));
	context->text(n.details_text_).set_text(has_battery ? format("Connected, battery at {}", note) : note.empty() ? "Not connected" : note);
	context->text(n.use_label_).set_text(d->is_connected ? "Disconnect" : d->is_busy ? "Cancel" : "Connect");
	context->text(n.forget_label_).set_text(is_sure ? "Forget It?" : "Forget");
	context->set_visible(context->parent(n.forget_label_), d->is_paired);
}

void give_up() {
	for(const Bluetooth::Device& d : Bluetooth::get_devices())
		if(d.is_busy && !d.is_paired) {
			Bluetooth::cancel(string{d.address});
			break;
		}
	Island::request_redraw(true);
}

bool has_settled() {
	return chrono::steady_clock::now() - changed_at >= k_settle;
}

void on_yes(string_view text) {
	if(!has_settled())
		return;
	if(!Bluetooth::answer(text) && field.is_started())
		field.select_all();
	Island::request_redraw(true);
}

string_view describe(Ask ask) {
	switch(ask) {
		case Ask::None:
			return {};
		case Ask::Confirm:
			return "Pair only if the device shows the same code.";
		case Ask::Allow:
			return "It has no code to compare. Pair only if it is yours.";
		case Ask::ShowCode:
			return "Type this code on the device, then press Return.";
		case Ask::EnterPin:
			return "It is in the manual. Often it is 0000 or 1234.";
		case Ask::EnterPasskey:
			return "Type the code that the device shows.";
	}
	return {};
}

void update_code(const Bluetooth::Prompt& p) {
	string code{p.code};
	size_t typed{min<size_t>(p.typed, code.size())};
	if(code.size() == k_passkey) { // in two groups, as it is easier to compare
		code.insert(k_passkey / 2, " ");
		typed += typed >= k_passkey / 2 ? 1 : 0;
	}
	context->text(n.code_typed_).set_text(string_view{code}.substr(0, typed));
	context->text(n.code_left_).set_text(string_view{code}.substr(typed));
	context->set_visible(n.code_typed_, typed > 0);
	explicit_bzero(code.data(), code.size());
}

void update_prompt() {
	const Bluetooth::Prompt p{Bluetooth::get_prompt()};
	const bool              is_new{shown_ask != p.ask};
	shown_ask = p.ask;
	context->set_visible(n.prompt_, p.ask != Ask::None);
	update_code(p);
	if(!is_new)
		return;
	field.stop();
	const bool has_field{p.ask == Ask::EnterPin || p.ask == Ask::EnterPasskey};
	const bool has_code{p.ask == Ask::Confirm || p.ask == Ask::ShowCode};
	context->set_visible(n.field_box_, has_field);
	context->set_visible(n.code_, has_code);
	context->set_visible(context->parent(n.yes_label_), p.ask != Ask::ShowCode);
	changed_at = chrono::steady_clock::now();
	if(p.ask == Ask::None)
		return;
	close_details();
	context->text(n.prompt_title_).set_text(Widgets::elide(format("Pair with {}{}", p.name, p.ask == Ask::Confirm || p.ask == Ask::Allow ? "?" : ""), fonts.label_font, Panel::k_content));
	context->text(n.prompt_text_).set_text(describe(p.ask));
	if(has_field)
		field.start(*context,
			n.field_box_,
			{
				.font_        = fonts.label_font,
				.placeholder_ = "Code",
				.width_       = Panel::k_content,
				.max_length_  = p.ask == Ask::EnterPin ? k_max_pin : k_passkey,
				.on_submit_   = on_yes,
				.on_cancel_   = give_up,
			});
}

void refresh() {
	const Bluetooth::State st{Bluetooth::get_state()};
	update_prompt();
	update_details();
	set_track(is_on() != st.is_switching);
	context->set_visible(n.track_, !st.is_loading && st.status != Bluetooth::Status::Unavailable);
	update_rows();
	update_note(st);
	fit();
}

// The pointer went to another row, or off the list: then what waited for that may move.
void on_row_leave(const Object::Event& e) {
	if(e.target_ != n.viewport_)
		Panel::show_plain(*context, e);
	if(!is_order_held || is_pointer_on_list())
		return;
	refresh();
	Island::request_redraw(true);
}

// BlueZ answers only after start(), so the first scan waits for a powered adapter.
void scan_once() {
	if(exchange(has_scanned, is_on()) || !is_on())
		return;
	if(ranges::none_of(Bluetooth::get_devices(), &Bluetooth::Device::is_busy)) // a scan slows a pairing down
		Bluetooth::refresh();
}

// The backend also calls this from within its actions, not only from process().
void on_bt([[maybe_unused]] Bluetooth::Update u) {
	if(!n.content_)
		return;
	refresh();
	scan_once();
	Island::request_redraw(true);
}

void on_back_click([[maybe_unused]] const Object::Event& e) {
	if(shown_ask != Ask::None) {
		give_up();
	} else if(!details_address.empty()) {
		close_details();
		refresh();
		Island::request_redraw(true);
	} else if(on_back) {
		on_back();
	}
}

void on_toggle_click([[maybe_unused]] const Object::Event& e) {
	Bluetooth::set_enabled(!is_on());
}

void on_scan_click([[maybe_unused]] const Object::Event& e) {
	if(!Bluetooth::get_state().is_scanning)
		Bluetooth::refresh();
}

void open_details(string_view address) {
	details_address = address;
	is_sure         = false;
	refresh();
	Island::request_redraw(true);
}

Row& row_of(uint32_t tag) {
	return tag < k_mine ? n.mine_rows_[tag] : n.other_rows_[tag - k_mine];
}

void on_more_click(const Object::Event& e) {
	open_details(string{row_of(e.tag_).address});
}

void on_row_click(const Object::Event& e) {
	// Copied: the action refreshes the rows before it returns.
	const string                   address{row_of(e.tag_).address};
	const Bluetooth::Device* const d{find_device(address)};
	if(!d || !has_settled())
		return;
	if(d->is_connected || d->is_busy)
		open_details(address);
	else
		Bluetooth::connect(address);
}

void on_use_click(const Object::Event&) {
	const string                   address{details_address};
	const Bluetooth::Device* const d{find_device(address)};
	if(!d || (d->is_connected && d->is_busy))
		return;
	const bool is_connected{d->is_connected};
	const bool is_busy{d->is_busy};
	close_details();
	if(is_connected)
		Bluetooth::disconnect(address);
	else if(is_busy)
		Bluetooth::cancel(address);
	else
		Bluetooth::connect(address);
	refresh(); // the action may have changed nothing yet
	Island::request_redraw(true);
}

void on_forget_click(const Object::Event&) {
	// Pairing again takes both devices, so the first click only asks.
	if(!is_sure) {
		is_sure = true;
		update_details();
		Island::request_redraw(true);
		return;
	}
	const string address{details_address};
	close_details();
	Bluetooth::forget(address);
	refresh();
	Island::request_redraw(true);
}

void build_header() {
	const Handle header{Panel::make_box(*context, n.content_, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween})};
	context->set_size_mode(header, Object::Axis::Horizontal, Object::SizeMode::Grow);

	const Handle left{Panel::make_box(*context, header, {.spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center})};
	Panel::make_back(*context, left, on_back_click);
	context->text(Widgets::make_text(*context, left, fonts.major_font, Panel::k_primary)).set_text("Bluetooth");

	n.track_ = Panel::make_switch(*context, header, on_toggle_click);
}

void build_row(Row& r, Handle parent, uint32_t tag) {
	r.box = Panel::make_button(*context, parent, {.height_ = k_row_h}, k_row_radius, Panel::Style::Plain, on_row_click, tag);
	context->set_layout(r.box, {.padding_ = {.right_ = k_row_end}, .spacing_ = Panel::k_gap_small, .align_ = Object::Alignment::Center});
	context->set_size_mode(r.box, Object::Axis::Horizontal, Object::SizeMode::Grow);
	context->set_size_mode(r.box, Object::Axis::Vertical, Object::SizeMode::Fixed);

	const Handle slot{context->create_group(r.box, {.width_ = k_slot, .height_ = k_slot})};
	context->set_layout(slot, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	r.disc = context->create_rect(slot, {.frame_ = {.width_ = k_disc, .height_ = k_disc}, .color_ = Panel::k_fill, .radius_ = k_disc / 2.f});
	context->set_layout(r.disc, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	r.icon = Panel::make_image(*context, r.disc, k_icon);
	context->image(r.icon).set_tint(Panel::k_primary);

	const Handle name_box{Panel::make_box(*context, r.box, {})};
	context->set_size_mode(name_box, Object::Axis::Horizontal, Object::SizeMode::Grow);
	r.name = Widgets::make_text(*context, name_box, fonts.label_font, Panel::k_primary);
	r.note = Widgets::make_text(*context, r.box, fonts.caption_font, Panel::k_secondary);
	r.more = Panel::make_button(*context, r.box, {.width_ = k_more, .height_ = k_more}, k_more / 2.f, Panel::Style::Plain, on_more_click, tag);
	Panel::make_icon(*context, r.more, "chevron", Panel::k_chevron, Panel::k_secondary);
	for(const Handle h : {r.box, r.more})
		context->on(h, Object::EventType::HoverLeave, on_row_leave);
}

Handle make_heading(string_view text) {
	const Handle h{context->create_group(n.list_, {.height_ = k_label_h})};
	context->set_layout(h, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween});
	context->set_size_mode(h, Object::Axis::Horizontal, Object::SizeMode::Grow);
	make_label(h, text);
	return h;
}

void build_list() {
	// No layout on the viewport: it would put the list back at the top each time it runs.
	n.viewport_ = context->create_group(n.content_, {.width_ = Panel::k_content});
	context->set_clip(n.viewport_, true);
	context->on(n.viewport_, Object::EventType::Scroll, on_scroll);
	context->on(n.viewport_, Object::EventType::HoverLeave, on_row_leave);

	n.list_ = context->create_group(n.viewport_, {.width_ = Panel::k_content});
	context->set_layout(n.list_, {.padding_ = {.bottom_ = Panel::k_padding}, .dir_ = Object::Direction::Column});
	context->set_size_mode(n.list_, Object::Axis::Vertical, Object::SizeMode::Fit);

	n.mine_ = make_heading("My Devices");
	for(size_t i{}; i < k_mine; ++i)
		build_row(n.mine_rows_[i], n.list_, static_cast<uint32_t>(i));

	n.others_ = make_heading("Other Devices");
	const Handle scan{context->create_group(n.others_, {.height_ = k_label_h})};
	context->set_layout(scan, {.padding_ = {.left_ = Panel::k_gap, .right_ = k_row_end}, .align_ = Object::Alignment::Center});
	context->set_size_mode(scan, Object::Axis::Horizontal, Object::SizeMode::Fit);
	context->on_click(scan, on_scan_click);
	n.scan_icon_ = Panel::make_icon(*context, scan, "refresh", k_mark, Panel::k_secondary);
	n.scan_text_ = make_label(scan, "Looking…");
	for(size_t i{}; i < k_others; ++i)
		build_row(n.other_rows_[i], n.list_, static_cast<uint32_t>(k_mine + i));
	n.hint_ = context->create_group(n.list_, {.height_ = k_row_h});
	context->set_layout(n.hint_, {.align_ = Object::Alignment::Center});
	context->set_size_mode(n.hint_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	make_label(n.hint_, "Put a device in pairing mode, and it shows up here.");
	n.rest_ = make_label(n.list_, {});
}

void build_details() {
	n.details_      = Panel::make_box(*context, n.content_, {.spacing_ = 4.f, .dir_ = Object::Direction::Column});
	n.details_name_ = Widgets::make_text(*context, n.details_, fonts.major_font, Panel::k_primary);
	n.details_text_ = make_label(n.details_, {});
	const Handle row{Panel::make_box(*context, n.details_, {.padding_ = {.top_ = 12.f}, .spacing_ = Panel::k_gap_small})};
	n.use_label_    = Panel::make_action(*context, row, k_half, fonts.caption_font, Panel::k_primary, {}, on_use_click);
	n.forget_label_ = Panel::make_action(*context, row, k_half, fonts.caption_font, Panel::k_red, {}, on_forget_click);
}

void build_prompt() {
	n.prompt_       = Panel::make_box(*context, n.content_, {.spacing_ = k_spacing, .dir_ = Object::Direction::Column, .align_ = Object::Alignment::Center});
	context->set_size_mode(n.prompt_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	n.prompt_title_ = Widgets::make_text(*context, n.prompt_, fonts.label_font, Panel::k_primary);
	n.code_         = Panel::make_box(*context, n.prompt_, {.padding_ = Object::Insets::xy(0.f, 4.f)});
	n.code_typed_   = Widgets::make_text(*context, n.code_, code_font, Panel::k_tertiary);
	n.code_left_    = Widgets::make_text(*context, n.code_, code_font, Panel::k_primary);
	n.field_box_    = Panel::make_box(*context, n.prompt_, {});
	n.prompt_text_  = make_label(n.prompt_, {});
	const Handle row{Panel::make_box(*context, n.prompt_, {.padding_ = {.top_ = 8.f}, .spacing_ = Panel::k_gap_small})};
	Panel::make_action(*context, row, k_half, fonts.caption_font, Panel::k_primary, "Cancel", [](const Object::Event&) { give_up(); });
	n.yes_label_ = Panel::make_action(*context, row, k_half, fonts.caption_font, Panel::k_accent, "Pair",
		[](const Object::Event&) { on_yes(field.is_started() ? field.get_text() : string_view{}); });
}

}

float CcBT::get_height() {
	return height;
}

void CcBT::start(Object::Context& ctx, Handle page, ControlCenter::Fonts arg_fonts, void (*arg_on_back)()) {
	context   = &ctx;
	root      = page;
	fonts     = arg_fonts;
	on_back   = arg_on_back;
	code_font = Api::load_font("Inter", k_code_font, Text::Weight::DemiBold);

	Bluetooth::start();
	Bluetooth::set_listener(on_bt);

	n.content_ = ctx.create_group(page);
	ctx.set_layout(page, {});
	ctx.set_layout(n.content_,
		{.padding_ = {.left_ = Panel::k_padding, .top_ = Panel::k_padding, .right_ = Panel::k_padding, .bottom_ = 0.f},
		 .spacing_ = k_spacing,
		 .dir_     = Object::Direction::Column});
	ctx.set_size_mode(n.content_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	ctx.set_size_mode(n.content_, Object::Axis::Vertical, Object::SizeMode::Grow);
	// A near miss between the buttons must not reach the island and close the page.
	ctx.set_clickable(n.content_, true);

	build_header();
	build_list();
	build_details();
	build_prompt();
	n.note_ = Panel::make_note(ctx, n.content_, fonts.label_font, fonts.caption_font);

	refresh();
	scan_once();
}

void CcBT::stop() {
	if(!n.content_)
		return;
	Bluetooth::set_listener(nullptr);
	Bluetooth::stop();
	field.stop();
	close_details();
	context->destroy(n.content_);
	context->clear_layout(root);
	n = {};
	Api::unload_font(exchange(code_font, {}));
	shown_on.reset();
	changed_at    = {};
	shown_ask     = Ask::None;
	is_order_held = false;
	has_scanned   = false;
	used_mine = used_others = 0;
	scroll_y                = 0.f;
}
