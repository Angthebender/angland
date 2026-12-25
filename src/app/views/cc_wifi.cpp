#include "cc_wifi.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <optional>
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
constexpr float k_row_radius{12.f};
constexpr float k_row_end{10.f};
constexpr float k_scan{24.f};

constexpr size_t k_rows{24};
constexpr size_t k_max_password{64};
constexpr size_t k_max_login{253};
constexpr float  k_sign_in_width{72.f};
constexpr float  k_sign_in_height{28.f};
constexpr float  k_text_max{Panel::k_content - k_slot - k_mark - k_row_end - 28.f};

struct Row {
	Handle box{}, icon{}, name{}, lock{};
	string ssid;
	int    level{-1};
	bool   needs_password{};
	bool   needs_login{}; // a user as well
};

struct Nodes {
	Handle content_{};
	Handle track_{};
	Handle current_label_{}, current_row_{}, current_name_{}, current_status_{};
	Handle others_header_{}, viewport_{}, list_{}, scan_icon_{}, scan_text_{};

	Handle prompt_{}, prompt_label_{}, message_{};
	Handle user_box_{}, password_box_{}, verify_row_{}, verify_{};
	Handle sign_in_{}, check_{};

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

void update_current(const Wifi::State& st) {
	const bool has_current{!st.ssid.empty()
		&& (st.status == Wifi::Status::Connected || st.status == Wifi::Status::Connecting)};
	context->set_visible(n.current_label_, has_current);
	context->set_visible(n.current_row_, has_current);
	if(!has_current)
		return;
	context->text(n.current_name_).set_text(Widgets::elide(st.ssid, fonts.label_font, k_text_max));
	context->text(n.current_status_)
		.set_text(st.status != Wifi::Status::Connected ? "Connecting…" : st.needs_sign_in ? "Not online yet" : "Connected");
	context->set_visible(n.sign_in_, st.status == Wifi::Status::Connected && st.needs_sign_in);
	context->set_visible(n.check_, st.status == Wifi::Status::Connected && !st.needs_sign_in);
}

string_view describe(Wifi::Error e) {
	switch(e) {
		case Wifi::Error::None:
			return {};
		case Wifi::Error::Denied:
			return "Permission denied";
		case Wifi::Error::WrongPassword:
			return "Incorrect password";
		case Wifi::Error::WrongLogin:
			return should_verify ? "Wrong login, or a certificate this computer cannot check" : "Wrong username or password";
		case Wifi::Error::NotFound:
			return "Network is out of range";
		case Wifi::Error::Unsupported:
			return "This network needs a saved profile";
		case Wifi::Error::Failed:
			return "Could not connect";
	}
	return {};
}

void show_message(string_view text) {
	context->set_visible(n.message_, !text.empty());
	context->text(n.message_).set_text(text);
}

void apply_scroll() {
	// The viewport takes whatever height the page leaves, which only layout knows.
	context->layout();
	const float list{static_cast<float>(used_rows) * k_row_h + Panel::k_padding};
	scroll_y = clamp(scroll_y, 0.f, max(0.f, list - context->get_frame(n.viewport_).height_));
	context->set_pos(n.list_, 0.f, -scroll_y);
}

void on_scroll(const Object::Event& e) {
	scroll_y += e.dy_;
	apply_scroll();
	Island::request_redraw(true);
}

void update_rows(bool is_on) {
	size_t used{};
	if(is_on) {
		for(const Wifi::Network& net : Wifi::get_networks()) {
			if(used == k_rows)
				break;
			if(net.is_active || net.ssid.empty())
				continue;
			Row& r{n.rows_[used++]};
			if(r.ssid != net.ssid) {
				r.ssid = net.ssid;
				context->text(r.name).set_text(Widgets::elide(r.ssid, fonts.label_font, k_text_max));
			}
			const int level{level_of(net.strength)};
			if(r.level != level) {
				r.level = level;
				Panel::upload(*context, r.icon, format("glyph-icons/{}", level_icon(level)), k_icon);
			}
			// Other secured networks need a saved profile; joining them reports that.
			r.needs_password = net.security == Wifi::Security::Personal && !net.is_saved;
			r.needs_login    = net.security == Wifi::Security::Enterprise && !net.is_saved;
			context->set_visible(r.lock, net.security != Wifi::Security::Open && !net.is_saved);
			context->set_visible(r.box, true);
		}
	}
	for(size_t i{used}; i < k_rows; ++i) {
		context->set_visible(n.rows_[i].box, false);
		release(n.rows_[i].ssid);
	}
	used_rows = used;
	context->set_visible(n.others_header_, is_on && prompt_ssid.empty());
	context->set_visible(n.viewport_, used > 0 && prompt_ssid.empty());
	apply_scroll();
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

void cancel_prompt() {
	close_prompt();
	update_rows(shown_on.value_or(false));
}

void join(string_view ssid, const Wifi::Login& login) {
	joining = ssid;
	show_message(Wifi::connect(ssid, login) ? string_view{} : describe(Wifi::get_error()));
}

void on_password(string_view pass) {
	if(has_login && user.get_text().empty())
		user.focus();
	else if(!pass.empty())
		join(prompt_ssid, {.user = has_login ? user.get_text() : string_view{}, .password = pass, .should_verify = should_verify});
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

bool is_enterprise(string_view ssid) {
	const auto networks{Wifi::get_networks()};
	const auto it{ranges::find(networks, ssid, &Wifi::Network::ssid)};
	return it != networks.end() && it->security == Wifi::Security::Enterprise;
}

void open_prompt(string_view ssid) {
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
	update_rows(true);
}

void refresh() {
	const Wifi::State st{Wifi::get_state()};
	const bool        is_on{is_usable(st.status)};
	const bool        has_joined{st.status == Wifi::Status::Connected && !joining.empty() && st.ssid == joining};
	if(!is_on || has_joined) {
		close_prompt();
		release(joining);
	}
	set_track(is_on);
	update_current(st);
	update_rows(is_on);
	update_scan();
}

void on_wifi(Wifi::Update u) {
	if(!n.content_)
		return;
	const Wifi::Error error{Wifi::get_error()};
	refresh();
	if(Wifi::has_flag(u, Wifi::Update::Error)) {
		// A saved password the network no longer accepts can only be replaced by asking for it.
		if((error == Wifi::Error::WrongPassword || error == Wifi::Error::WrongLogin) && prompt_ssid.empty() && !joining.empty())
			open_prompt(joining);
		show_message(describe(error));
	}
	// The daemon answers only after start(), so the first scan waits for a usable device.
	if(!has_scanned && is_usable(Wifi::get_state().status)) {
		has_scanned = Wifi::scan();
		update_scan();
	}
	Island::request_redraw(true);
}

void on_back_click([[maybe_unused]] const Object::Event& e) {
	if(!prompt_ssid.empty()) {
		cancel_prompt();
		Island::request_redraw(true);
		return;
	}
	if(on_back)
		on_back();
}

void on_toggle_click([[maybe_unused]] const Object::Event& e) {
	// The radio answers through on_wifi.
	if(Wifi::get_state().status != Wifi::Status::Unavailable)
		Wifi::set_enabled(!shown_on.value_or(false));
}

void on_scan_click([[maybe_unused]] const Object::Event& e) {
	if(Wifi::get_state().is_scanning || !Wifi::scan())
		return;
	update_scan();
	Island::request_redraw(true);
}

void on_row_click(const Object::Event& e) {
	const Row& r{n.rows_[e.tag_]};
	if(r.ssid.empty())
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
	n.current_row_  = Panel::make_box(*context, n.content_,
		{.padding_ = {.top_ = 4.f, .right_ = k_row_end, .bottom_ = 4.f}, .spacing_ = 12.f, .align_ = Object::Alignment::Center});
	context->set_size_mode(n.current_row_, Object::Axis::Horizontal, Object::SizeMode::Grow);

	const Handle slot{context->create_group(n.current_row_, {.width_ = k_slot, .height_ = k_slot})};
	context->set_layout(slot, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	Panel::make_icon(*context, slot, "wifi_3", k_icon, Panel::k_primary);

	const Handle text{Panel::make_box(*context, n.current_row_, {.spacing_ = 2.f, .dir_ = Object::Direction::Column})};
	context->set_size_mode(text, Object::Axis::Horizontal, Object::SizeMode::Grow);
	n.current_name_   = Widgets::make_text(*context, text, fonts.label_font, Panel::k_primary);
	n.current_status_ = Widgets::make_text(*context, text, fonts.caption_font, Panel::k_secondary);

	n.sign_in_ = Panel::make_button(*context, n.current_row_, {.width_ = k_sign_in_width, .height_ = k_sign_in_height}, k_sign_in_height / 2.f,
		Panel::Style::Filled, [](const Object::Event&) { Control::open_sign_in(); });
	context->text(Widgets::make_text(*context, n.sign_in_, fonts.caption_font, Panel::k_primary)).set_text("Sign In");
	context->set_visible(n.sign_in_, false);
	n.check_ = Panel::make_icon(*context, n.current_row_, "check", k_mark, Panel::k_accent);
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
	context->set_visible(n.prompt_, false);
	n.message_ = make_label(n.content_, {});
	context->text(n.message_).set_color(Panel::k_primary);
	context->set_visible(n.message_, false);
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

	// No layout on the viewport: it would put the list back at the top each time it runs.
	n.viewport_ = context->create_group(n.content_);
	context->set_size_mode(n.viewport_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	context->set_size_mode(n.viewport_, Object::Axis::Vertical, Object::SizeMode::Grow);
	context->set_clip(n.viewport_, true);
	context->on(n.viewport_, Object::EventType::Scroll, on_scroll);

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
	}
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
	has_scanned = false;
	used_rows   = 0;
	scroll_y    = 0.f;
	context->destroy(n.content_);
	context->clear_layout(root);
	for(Row& r : n.rows_)
		release(r.ssid);
	n = {};
	shown_on.reset();
}
