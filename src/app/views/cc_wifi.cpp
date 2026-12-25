#include "cc_wifi.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "text_field.hpp"
#include "widgets.hpp"
#include "app/control.hpp"
#include "app/island.hpp"
#include "backend/wifi/wifi.hpp"
#include "utils/memory.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_slot{36.f};
constexpr float k_icon{20.f};
constexpr float k_mark{16.f};
constexpr float k_row_h{40.f};
constexpr float k_current_h{48.f};
constexpr float k_row_radius{12.f};
constexpr float k_row_end{10.f};
constexpr float k_scan{24.f};

constexpr size_t k_rows{24};
constexpr size_t k_max_password{64};
constexpr size_t k_max_login{253};
constexpr float  k_sign_in_width{72.f};
constexpr float  k_sign_in_height{28.f};
constexpr float  k_more{26.f}; // opens the details of a row
constexpr float  k_action{32.f};
constexpr float  k_gone{.4f}; // opacity of a network that went away under the pointer
constexpr float  k_text_max{Panel::k_content - k_slot - k_mark - k_more - k_row_end - 34.f};
constexpr float  k_status_max{Panel::k_content - k_slot - k_mark - Panel::k_chevron - k_row_end - 48.f};

struct Row {
	Handle box{}, icon{}, name{}, lock{}, more{};
	string ssid;
	int    level{-1};
	bool   needs_password{};
	bool   needs_login{}; // a user as well
};

struct Nodes {
	Handle content_{};
	Handle track_{};
	Handle current_label_{}, current_row_{}, current_icon_{}, current_name_{}, current_status_{}, current_more_{};
	Handle others_header_{}, viewport_{}, list_{}, scan_icon_{}, scan_text_{}, rest_{};
	Handle note_{}, note_title_{}, note_text_{};

	Handle prompt_{}, prompt_label_{}, message_{};
	Handle user_box_{}, password_box_{}, verify_row_{}, verify_{}, join_label_{};
	Handle sign_in_{}, check_{};

	Handle details_{}, details_name_{}, details_text_{}, forget_label_{}, use_label_{};

	array<Row, k_rows> rows_{};
};

ControlCenter::Fonts fonts{};
Object::Context*     context{};
Handle               root{};
Nodes                n{};
optional<bool>       shown_on{};
TextField            user{};
TextField            password{};
bool                 has_login{};   // the prompt asks for a user too
bool                 should_verify{true};
string               prompt_ssid{}; // network the password prompt is for; empty while it is closed
string               joining{};     // network last asked to join
string               details_ssid{}; // network the details are of; empty while they are closed
string               notice{};       // what went wrong last, in place of the status of the current network
bool                 is_sure{};      // the next click on Forget does it
bool                 is_order_held{}; // the pointer is on the list, so the rows stay where they are
int                  current_level{-1};
bool                 has_scanned{};
size_t               used_rows{};
float                scroll_y{};
void (*on_back)(){};

using Utils::release;

Handle make_label(Handle parent, string_view text) {
	const Handle h{Widgets::make_text(*context, parent, fonts.caption_font, Panel::k_secondary)};
	context->text(h).set_text(text);
	return h;
}

string_view level_icon(int level) {
	switch(level) {
		case 3:
			return "wifi_3";
		case 2:
			return "wifi_2";
		default:
			return "wifi_1";
	}
}

int level_of(uint8_t strength) {
	if(strength >= 67)
		return 3;
	return strength >= 34 ? 2 : 1;
}

bool is_usable(Wifi::Status s) {
	return s != Wifi::Status::Unavailable && s != Wifi::Status::Off;
}

void set_track(bool is_on) {
	if(shown_on == is_on)
		return;
	Panel::set_switch(*context, n.track_, is_on, shown_on.has_value());
	shown_on = is_on;
}

/// @brief Looks through what is in range; null for a network that is not.
const Wifi::Network* find_network(string_view ssid) {
	const auto networks{Wifi::get_networks()};
	const auto it{ranges::find(networks, ssid, &Wifi::Network::ssid)};
	return it == networks.end() ? nullptr : &*it;
}

bool is_list_shown() {
	return prompt_ssid.empty() && details_ssid.empty();
}

// The row is there without a network too: if it came and went, the list below would move under the pointer.
void update_current(const Wifi::State& st) {
	const bool is_shown{is_usable(st.status) && details_ssid.empty()};
	context->set_visible(n.current_label_, is_shown);
	context->set_visible(n.current_row_, is_shown);
	if(!is_shown)
		return;
	const bool   is_connected{st.status == Wifi::Status::Connected && !st.ssid.empty()};
	const bool   has_current{is_connected || st.status == Wifi::Status::Connecting};
	const string name{has_current ? string{st.ssid} : string{"Not Connected"}};
	const bool   has_sign_in{is_connected && st.needs_sign_in};
	string_view  status{"Choose a network below"};
	if(!notice.empty())
		status = notice;
	else if(st.status == Wifi::Status::Connecting)
		status = "Connecting…";
	else if(is_connected)
		status = st.needs_sign_in ? "Not online yet" : "Connected";
	context->text(n.current_name_).set_text(Widgets::elide(name, fonts.label_font, k_text_max));
	context->text(n.current_status_).set_text(Widgets::elide(status, fonts.caption_font, k_status_max - (has_sign_in ? k_sign_in_width - k_mark : 0.f)));
	context->text(n.current_status_).set_color(notice.empty() ? Panel::k_secondary : Panel::k_primary);
	context->set_opacity(n.current_icon_, is_connected ? 1.f : k_gone);
	if(const int level{is_connected ? level_of(st.strength) : 3}; current_level != level) {
		current_level = level;
		Panel::upload(*context, n.current_icon_, format("glyph-icons/{}", level_icon(level)), k_icon);
	}
	context->set_visible(n.sign_in_, has_sign_in);
	context->set_visible(n.check_, is_connected && !has_sign_in);
	context->set_visible(n.current_more_, has_current);
	context->set_clickable(n.current_row_, has_current);
	context->set_hoverable(n.current_row_, has_current);
}

/// @brief Says in the middle of the page why there is no list.
void update_note(const Wifi::State& st) {
	string_view title{};
	string_view text{};
	if(st.is_loading) {
	} else if(!st.has_service) {
		title = "Wi-Fi Is Not Available";
		text  = "NetworkManager is not running on this computer.";
	} else if(st.status == Wifi::Status::Unavailable) {
		title = "No Wi-Fi Adapter";
		text  = "Once you plug one in, it shows up here.";
	} else if(st.status == Wifi::Status::Off) {
		title = "Wi-Fi Is Off";
		text  = st.is_blocked ? "A switch or a key on this computer turned it off." : "Turn it on to see the networks around you.";
	} else if(used_rows == 0 && is_list_shown()) {
		title = st.is_scanning ? "Looking for Networks…" : st.ssid.empty() ? "No Networks" : "No Other Networks";
		text  = st.is_scanning ? "" : "None is in range right now.";
	}
	context->set_visible(n.note_, !title.empty());
	context->text(n.note_title_).set_text(title);
	context->text(n.note_text_).set_text(text);
	context->set_visible(n.note_text_, !text.empty());
}

string_view describe(Wifi::Error e, string_view ssid) {
	switch(e) {
		case Wifi::Error::None:
			return {};
		case Wifi::Error::Denied:
			return "Not allowed for this user";
		case Wifi::Error::WrongPassword:
			return "Incorrect password";
		case Wifi::Error::WrongLogin:
			return should_verify ? "Wrong login, or a certificate this computer cannot check" : "Wrong username or password";
		case Wifi::Error::NotFound:
			return "Out of range";
		case Wifi::Error::Unsupported: {
			const Wifi::Network* const net{find_network(ssid)};
			return net && net->security == Wifi::Security::Wep ? "WEP is no longer safe" : "ask its administrator";
		}
		case Wifi::Error::Failed:
			return "Could not connect";
	}
	return {};
}

void show_message(string_view text) {
	context->set_visible(n.message_, !text.empty());
	context->text(n.message_).set_text(text);
}

/// @brief Says what went wrong where the user looks: under the password, or in the row of the current network.
void report(Wifi::Error e, string_view ssid) {
	if(!prompt_ssid.empty() && prompt_ssid == ssid) {
		show_message(describe(e, ssid));
		if(e == Wifi::Error::WrongPassword || e == Wifi::Error::WrongLogin) {
			password.focus();
			password.select_all();
		}
		return;
	}
	const string_view text{describe(e, ssid)};
	notice = ssid.empty() ? string{text} : format("{}: {}", ssid, text);
}

void apply_scroll() {
	// The viewport takes whatever height the page leaves, which only layout knows.
	context->layout();
	const float list{context->get_frame(n.list_).height_};
	scroll_y = clamp(scroll_y, 0.f, max(0.f, list - context->get_frame(n.viewport_).height_));
	context->set_pos(n.list_, 0.f, -scroll_y);
}

void on_scroll(const Object::Event& e) {
	scroll_y += e.dy_;
	apply_scroll();
	Island::request_redraw(true);
}

bool is_pointer_on_list() {
	for(Handle h{context->get_hovered()}; h; h = context->parent(h))
		if(h == n.viewport_)
			return true;
	return false;
}

void fill(Row& r, const Wifi::Network& net) {
	if(r.ssid != net.ssid) {
		r.ssid = net.ssid;
		context->text(r.name).set_text(Widgets::elide(r.ssid, fonts.label_font, k_text_max));
	}
	const int level{level_of(net.strength)};
	if(r.level != level) {
		r.level = level;
		Panel::upload(*context, r.icon, format("glyph-icons/{}", level_icon(level)), k_icon);
	}
	r.needs_password = net.security == Wifi::Security::Personal && !net.is_saved;
	r.needs_login    = net.security == Wifi::Security::Enterprise && !net.is_saved;
	context->set_visible(r.lock, net.security != Wifi::Security::Open);
	context->set_opacity(r.more, net.is_saved ? 1.f : 0.f); // it keeps its place, so that the locks stand in line
	context->set_clickable(r.more, net.is_saved);
	context->set_hoverable(r.more, net.is_saved);
	context->set_opacity(r.box, 1.f);
	context->set_visible(r.box, true);
}

void update_rows(bool is_on) {
	const auto networks{is_on ? Wifi::get_networks() : span<const Wifi::Network>{}};
	const auto is_listed = [](const Wifi::Network& net) { return !net.is_active && !net.ssid.empty(); };
	size_t     used{};
	// Under the pointer every row stays where it is; one that went away fades, and new ones come last.
	is_order_held = used_rows > 0 && is_list_shown() && is_pointer_on_list();
	if(is_order_held)
		for(; used < used_rows; ++used) {
			Row& r{n.rows_[used]};
			if(const Wifi::Network* const net{find_network(r.ssid)})
				fill(r, *net);
			else
				context->set_opacity(r.box, k_gone);
		}
	const size_t held{used};
	size_t       left_out{};
	for(const Wifi::Network& net : networks) {
		if(!is_listed(net) || ranges::contains(n.rows_.begin(), n.rows_.begin() + static_cast<ptrdiff_t>(held), net.ssid, &Row::ssid))
			continue;
		if(used == k_rows)
			++left_out;
		else
			fill(n.rows_[used++], net);
	}
	for(size_t i{used}; i < k_rows; ++i) {
		context->set_visible(n.rows_[i].box, false);
		release(n.rows_[i].ssid);
	}
	used_rows = used;
	context->set_visible(n.rest_, left_out > 0);
	if(left_out > 0)
		context->text(n.rest_).set_text(format("{} more with a weaker signal", left_out));
	context->set_visible(n.others_header_, is_on && is_list_shown());
	context->set_visible(n.viewport_, used > 0 && is_list_shown());
	update_note(Wifi::get_state());
	apply_scroll();
}

// The pointer went to another row, or off the list: then what waited for that may move.
void on_row_leave(const Object::Event& e) {
	if(e.target_ != n.viewport_)
		Panel::show_plain(*context, e);
	if(!is_order_held || is_pointer_on_list())
		return;
	update_rows(shown_on.value_or(false));
	Island::request_redraw(true);
}

void update_scan() {
	const bool is_scanning{Wifi::get_state().is_scanning};
	context->set_visible(n.scan_icon_, !is_scanning);
	context->set_visible(n.scan_text_, is_scanning);
}

void close_prompt() {
	user.stop();
	password.stop();
	release(prompt_ssid);
	context->set_visible(n.prompt_, false);
	show_message({});
}

void refresh();

void cancel_prompt() {
	close_prompt();
	refresh();
}

void close_details() {
	release(details_ssid);
	is_sure = false;
	context->set_visible(n.details_, false);
}

void join(string_view ssid, const Wifi::Login& login) {
	joining = ssid;
	release(notice);
	show_message({});
	if(!Wifi::connect(ssid, login))
		report(Wifi::get_error(), ssid);
	refresh();
}

void on_password(string_view pass) {
	if(has_login && user.get_text().empty())
		user.focus();
	else if(!pass.empty())
		join(string{prompt_ssid}, {.user = has_login ? user.get_text() : string_view{}, .password = pass, .should_verify = should_verify});
}

void on_tab() {
	user.is_focused() ? password.focus() : user.focus();
	Island::request_redraw(true);
}

void on_verify_click(const Object::Event&) {
	should_verify = !should_verify;
	Panel::set_switch(*context, n.verify_, should_verify, true);
	Island::request_redraw(true);
}

void on_join_click(const Object::Event&) {
	on_password(password.get_text());
	Island::request_redraw(true);
}

bool is_enterprise(string_view ssid) {
	const Wifi::Network* const net{find_network(ssid)};
	return net && net->security == Wifi::Security::Enterprise;
}

void open_prompt(string_view ssid) {
	close_details();
	release(notice);
	prompt_ssid   = ssid;
	has_login     = is_enterprise(ssid);
	should_verify = true;
	user.stop();
	password.stop();
	Panel::set_switch(*context, n.verify_, true, false);
	context->set_visible(n.user_box_, has_login);
	context->set_visible(n.verify_row_, has_login);
	context->text(n.prompt_label_)
		.set_text(Widgets::elide(has_login ? format("Log in to {}", ssid) : format("Password for {}", ssid), fonts.caption_font, Panel::k_content));
	context->set_visible(n.prompt_, true);
	password.start(*context,
		n.password_box_,
		{
			.font_        = fonts.label_font,
			.placeholder_ = "Password",
			.width_       = Panel::k_content,
			.is_password_ = true,
			.max_length_  = has_login ? k_max_login : k_max_password,
			.on_submit_   = on_password,
			.on_cancel_   = cancel_prompt,
			.on_tab_      = has_login ? on_tab : nullptr,
		});
	if(has_login)
		user.start(*context,
			n.user_box_,
			{
				.font_        = fonts.label_font,
				.placeholder_ = "Username or email",
				.width_       = Panel::k_content,
				.max_length_  = k_max_login,
				.on_submit_   = [](string_view) { password.focus(); },
				.on_cancel_   = cancel_prompt,
				.on_tab_      = on_tab,
			});
	refresh();
}

void update_prompt(const Wifi::State& st) {
	if(prompt_ssid.empty())
		return;
	const bool is_joining{st.status == Wifi::Status::Connecting && st.ssid == prompt_ssid};
	context->text(n.join_label_).set_text(is_joining ? "Joining…" : "Join");
}

void update_details(const Wifi::State& st) {
	if(details_ssid.empty())
		return;
	const Wifi::Network* const net{find_network(details_ssid)};
	const bool                 is_current{st.ssid == details_ssid};
	const bool                 is_saved{ranges::contains(Wifi::get_saved(), string_view{details_ssid})};
	if(!is_current && !is_saved) { // forgotten
		close_details();
		return;
	}
	string_view text{"Saved, out of range"};
	if(is_current)
		text = st.status == Wifi::Status::Connecting ? "Connecting…" : st.needs_sign_in ? "Not online yet" : "Connected";
	else if(net)
		text = net->security == Wifi::Security::Open ? "Saved, not protected" : "Saved, protected";
	context->text(n.details_name_).set_text(Widgets::elide(details_ssid, fonts.major_font, Panel::k_content));
	context->text(n.details_text_).set_text(text);
	context->text(n.forget_label_).set_text(is_sure ? "Forget It?" : "Forget");
	context->set_visible(context->parent(n.forget_label_), is_saved);
	context->text(n.use_label_).set_text(!is_current ? "Join" : st.status == Wifi::Status::Connecting ? "Cancel" : "Disconnect");
}

void open_details(string_view ssid) {
	details_ssid = ssid;
	is_sure      = false;
	context->set_visible(n.details_, true);
	refresh();
}

void on_use_click(const Object::Event&) {
	const string ssid{details_ssid};
	const bool   is_current{Wifi::get_state().ssid == ssid};
	close_details();
	if(is_current) {
		release(joining);
		release(notice);
		Wifi::disconnect();
		refresh();
	} else {
		join(ssid, {});
	}
	Island::request_redraw(true);
}

void on_forget_click(const Object::Event&) {
	// The password goes with it, so the first click only asks.
	if(!is_sure) {
		is_sure = true;
		update_details(Wifi::get_state());
	} else {
		const string ssid{details_ssid};
		release(notice);
		if(Wifi::get_state().ssid == ssid && Wifi::get_state().status == Wifi::Status::Connecting)
			Wifi::disconnect();
		close_details();
		if(!Wifi::forget(ssid))
			notice = "Could not forget it";
		refresh();
	}
	Island::request_redraw(true);
}

void refresh() {
	const Wifi::State st{Wifi::get_state()};
	const bool        is_on{is_usable(st.status)};
	const bool        has_joined{st.status == Wifi::Status::Connected && !joining.empty() && st.ssid == joining};
	if(!is_on || has_joined) {
		close_prompt();
		release(joining);
		release(notice);
	}
	if(!is_on)
		close_details();
	update_details(st);
	update_prompt(st);
	set_track(is_on);
	context->set_visible(n.track_, !st.is_loading && st.status != Wifi::Status::Unavailable);
	context->set_opacity(n.track_, st.is_blocked ? k_gone : 1.f);
	update_current(st);
	update_rows(is_on);
	update_scan();
}

// The daemon answers only after start(), so the first scan waits for a usable device.
void scan_once() {
	if(has_scanned || !is_usable(Wifi::get_state().status))
		return;
	has_scanned = Wifi::scan();
	update_scan();
	update_note(Wifi::get_state());
}

void on_wifi(Wifi::Update u) {
	if(!n.content_)
		return;
	const Wifi::Error error{Wifi::get_error()};
	if(Wifi::has_flag(u, Wifi::Update::Error)) {
		// A saved password the network no longer accepts can only be replaced by asking for it.
		if((error == Wifi::Error::WrongPassword || error == Wifi::Error::WrongLogin) && prompt_ssid.empty() && !joining.empty())
			open_prompt(string{joining});
		report(error, joining);
	}
	refresh();
	scan_once();
	Island::request_redraw(true);
}

void on_back_click([[maybe_unused]] const Object::Event& e) {
	if(!prompt_ssid.empty()) {
		cancel_prompt();
		Island::request_redraw(true);
		return;
	}
	if(!details_ssid.empty()) {
		close_details();
		refresh();
		Island::request_redraw(true);
		return;
	}
	if(on_back)
		on_back();
}

void on_toggle_click([[maybe_unused]] const Object::Event& e) {
	// The radio answers through on_wifi.
	if(const Wifi::State st{Wifi::get_state()}; st.status != Wifi::Status::Unavailable && !st.is_blocked)
		Wifi::set_enabled(!shown_on.value_or(false));
}

void on_scan_click([[maybe_unused]] const Object::Event& e) {
	if(Wifi::get_state().is_scanning || !Wifi::scan())
		return;
	update_scan();
	update_note(Wifi::get_state());
	Island::request_redraw(true);
}

void on_more_click(const Object::Event& e) {
	if(const string ssid{n.rows_[e.tag_].ssid}; !ssid.empty())
		open_details(ssid);
	Island::request_redraw(true);
}

void on_current_click(const Object::Event&) {
	if(const string ssid{Wifi::get_state().ssid}; !ssid.empty() && prompt_ssid.empty())
		open_details(ssid);
	Island::request_redraw(true);
}

void on_row_click(const Object::Event& e) {
	const Row& r{n.rows_[e.tag_]};
	if(r.ssid.empty() || r.ssid == Wifi::get_state().ssid)
		return;
	// Copied: opening the prompt or joining may refresh the rows.
	const string ssid{r.ssid};
	if(r.needs_password || r.needs_login) {
		show_message({});
		open_prompt(ssid);
	} else {
		join(ssid, {});
	}
	Island::request_redraw(true);
}

void build_header() {
	const Handle header{Panel::make_box(*context, n.content_, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween})};
	context->set_size_mode(header, Object::Axis::Horizontal, Object::SizeMode::Grow);

	const Handle left{Panel::make_box(*context, header, {.spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center})};
	Panel::make_back(*context, left, on_back_click);
	context->text(Widgets::make_text(*context, left, fonts.major_font, Panel::k_primary)).set_text("Wi-Fi");

	n.track_ = Panel::make_switch(*context, header, on_toggle_click);
}

void build_current() {
	n.current_label_ = make_label(n.content_, "Current Network");
	n.current_row_   = Panel::make_button(
        *context, n.content_, {.height_ = k_current_h}, k_row_radius, Panel::Style::Plain, on_current_click);
	context->set_layout(n.current_row_, {.padding_ = {.right_ = k_row_end}, .spacing_ = 12.f, .align_ = Object::Alignment::Center});
	context->set_size_mode(n.current_row_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	context->set_size_mode(n.current_row_, Object::Axis::Vertical, Object::SizeMode::Fixed);

	const Handle slot{context->create_group(n.current_row_, {.width_ = k_slot, .height_ = k_slot})};
	context->set_layout(slot, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	n.current_icon_ = Panel::make_icon(*context, slot, "wifi_3", k_icon, Panel::k_primary);

	const Handle text{Panel::make_box(*context, n.current_row_, {.spacing_ = 2.f, .dir_ = Object::Direction::Column})};
	context->set_size_mode(text, Object::Axis::Horizontal, Object::SizeMode::Grow);
	n.current_name_   = Widgets::make_text(*context, text, fonts.label_font, Panel::k_primary);
	n.current_status_ = Widgets::make_text(*context, text, fonts.caption_font, Panel::k_secondary);

	n.sign_in_ = Panel::make_button(*context, n.current_row_, {.width_ = k_sign_in_width, .height_ = k_sign_in_height}, k_sign_in_height / 2.f,
		Panel::Style::Filled, [](const Object::Event&) { Control::open_sign_in(); });
	context->text(Widgets::make_text(*context, n.sign_in_, fonts.caption_font, Panel::k_primary)).set_text("Sign In");
	context->set_visible(n.sign_in_, false);
	n.check_        = Panel::make_icon(*context, n.current_row_, "check", k_mark, Panel::k_accent);
	n.current_more_ = Panel::make_icon(*context, n.current_row_, "chevron", Panel::k_chevron, Panel::k_tertiary);
}

Handle make_action(Handle parent, float width, const Color& color, string_view label, Object::EventCallback on_click) {
	const Handle button{
		Panel::make_button(*context, parent, {.width_ = width, .height_ = k_action}, k_action / 2.f, Panel::Style::Filled, on_click)};
	const Handle text{Widgets::make_text(*context, button, fonts.caption_font, color)};
	context->text(text).set_text(label);
	return text;
}

void build_details() {
	constexpr float k_half{(Panel::k_content - Panel::k_gap_small) / 2.f};
	n.details_      = Panel::make_box(*context, n.content_, {.spacing_ = 4.f, .dir_ = Object::Direction::Column});
	n.details_name_ = Widgets::make_text(*context, n.details_, fonts.major_font, Panel::k_primary);
	n.details_text_ = make_label(n.details_, {});
	const Handle row{Panel::make_box(*context, n.details_, {.padding_ = {.top_ = 12.f}, .spacing_ = Panel::k_gap_small})};
	n.use_label_    = make_action(row, k_half, Panel::k_primary, {}, on_use_click);
	n.forget_label_ = make_action(row, k_half, Panel::k_red, "Forget", on_forget_click);
	context->set_visible(n.details_, false);
}

void build_note() {
	n.note_ = context->create_group(n.content_);
	context->set_layout(n.note_,
		{.padding_ = {.bottom_ = Panel::k_button}, // the middle of the page, not of what is under the header
		 .spacing_ = 4.f,
		 .dir_     = Object::Direction::Column,
		 .align_   = Object::Alignment::Center,
		 .justify_ = Object::Justify::Center});
	context->set_size_mode(n.note_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	context->set_size_mode(n.note_, Object::Axis::Vertical, Object::SizeMode::Grow);
	n.note_title_ = Widgets::make_text(*context, n.note_, fonts.label_font, Panel::k_primary);
	n.note_text_  = make_label(n.note_, {});
}

void build_prompt() {
	n.prompt_ = Panel::make_box(*context, n.content_, {.spacing_ = 8.f, .dir_ = Object::Direction::Column});
	n.prompt_label_ = make_label(n.prompt_, {});
	n.user_box_     = Panel::make_box(*context, n.prompt_, {});
	n.password_box_ = Panel::make_box(*context, n.prompt_, {});
	n.verify_row_   = context->create_group(n.prompt_, {.width_ = Panel::k_content, .height_ = k_row_h});
	context->set_layout(n.verify_row_, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween});
	make_label(n.verify_row_, "Check that the network is genuine");
	n.verify_ = Panel::make_switch(*context, n.verify_row_, on_verify_click);
	constexpr float k_half{(Panel::k_content - Panel::k_gap_small) / 2.f};
	const Handle    row{Panel::make_box(*context, n.prompt_, {.spacing_ = Panel::k_gap_small})};
	make_action(row, k_half, Panel::k_primary, "Cancel", [](const Object::Event&) {
		cancel_prompt();
		Island::request_redraw(true);
	});
	n.join_label_ = make_action(row, k_half, Panel::k_accent, "Join", on_join_click);
	// Under the buttons, which would jump away from the pointer otherwise.
	n.message_ = make_label(n.prompt_, {});
	context->text(n.message_).set_color(Panel::k_red);
	context->set_visible(n.message_, false);
	context->set_visible(n.prompt_, false);
}

void build_others() {
	n.others_header_ =
		Panel::make_box(*context, n.content_, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween});
	context->set_size_mode(n.others_header_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	make_label(n.others_header_, "Other Networks");

	const Handle scan{context->create_group(n.others_header_, {.height_ = k_scan})};
	context->set_layout(scan, {.padding_ = {.left_ = 12.f}, .align_ = Object::Alignment::Center});
	context->set_size_mode(scan, Object::Axis::Horizontal, Object::SizeMode::Fit);
	context->on_click(scan, on_scan_click);
	n.scan_icon_ = Panel::make_icon(*context, scan, "refresh", k_mark, Panel::k_secondary);
	n.scan_text_ = make_label(scan, "Scanning…");

	build_prompt();
	build_details();

	// No layout on the viewport: it would put the list back at the top each time it runs.
	n.viewport_ = context->create_group(n.content_);
	context->set_size_mode(n.viewport_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	context->set_size_mode(n.viewport_, Object::Axis::Vertical, Object::SizeMode::Grow);
	context->set_clip(n.viewport_, true);
	context->on(n.viewport_, Object::EventType::Scroll, on_scroll);
	context->on(n.viewport_, Object::EventType::HoverLeave, on_row_leave);

	n.list_ = context->create_group(n.viewport_, {.width_ = Panel::k_content});
	context->set_layout(n.list_, {.padding_ = {.bottom_ = Panel::k_padding}, .dir_ = Object::Direction::Column});
	context->set_size_mode(n.list_, Object::Axis::Vertical, Object::SizeMode::Fit);

	for(size_t i{}; i < k_rows; ++i) {
		Row& r{n.rows_[i]};
		r.box = Panel::make_button(
			*context, n.list_, {.height_ = k_row_h}, k_row_radius, Panel::Style::Plain, on_row_click, static_cast<uint32_t>(i));
		context->set_layout(r.box, {.padding_ = {.right_ = k_row_end}, .spacing_ = 12.f, .align_ = Object::Alignment::Center});
		context->set_size_mode(r.box, Object::Axis::Horizontal, Object::SizeMode::Grow);
		context->set_size_mode(r.box, Object::Axis::Vertical, Object::SizeMode::Fixed);

		const Handle slot{context->create_group(r.box, {.width_ = k_slot, .height_ = k_slot})};
		context->set_layout(slot, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
		r.icon = Panel::make_icon(*context, slot, "wifi_1", k_icon, Panel::k_primary);

		const Handle name_box{Panel::make_box(*context, r.box, {})};
		context->set_size_mode(name_box, Object::Axis::Horizontal, Object::SizeMode::Grow);
		r.name = Widgets::make_text(*context, name_box, fonts.label_font, Panel::k_primary);
		r.lock = Panel::make_icon(*context, r.box, "lock", k_mark, Panel::k_tertiary);
		r.more = Panel::make_button(*context, r.box, {.width_ = k_more, .height_ = k_more}, k_more / 2.f, Panel::Style::Plain, on_more_click,
			static_cast<uint32_t>(i));
		Panel::make_icon(*context, r.more, "chevron", Panel::k_chevron, Panel::k_secondary);
		for(const Handle h : {r.box, r.more})
			context->on(h, Object::EventType::HoverLeave, on_row_leave);
	}
	n.rest_ = make_label(n.list_, {});
	context->set_visible(n.rest_, false);
	build_note();
}

}

void CcWifi::start(Object::Context& ctx, Handle page, ControlCenter::Fonts arg_fonts, void (*arg_on_back)()) {
	context = &ctx;
	root    = page;
	fonts   = arg_fonts;
	on_back = arg_on_back;

	Wifi::start();
	Wifi::set_listener(on_wifi);

	n.content_ = ctx.create_group(page);
	ctx.set_layout(page, {});
	ctx.set_layout(n.content_,
		{.padding_ = {.left_ = Panel::k_padding, .top_ = Panel::k_padding, .right_ = Panel::k_padding, .bottom_ = 0.f}, .spacing_ = 8.f, .dir_ = Object::Direction::Column});
	ctx.set_size_mode(n.content_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	ctx.set_size_mode(n.content_, Object::Axis::Vertical, Object::SizeMode::Grow);

	build_header();
	build_current();
	build_others();

	refresh();
	scan_once();
}

void CcWifi::stop() {
	if(!n.content_)
		return;
	Wifi::set_listener(nullptr);
	Wifi::stop();
	user.stop();
	password.stop();
	release(prompt_ssid);
	release(joining);
	release(details_ssid);
	release(notice);
	is_sure       = false;
	is_order_held = false;
	current_level = -1;
	has_scanned   = false;
	used_rows   = 0;
	scroll_y    = 0.f;
	context->destroy(n.content_);
	context->clear_layout(root);
	for(Row& r : n.rows_)
		release(r.ssid);
	n = {};
	shown_on.reset();
}
