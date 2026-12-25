#include "app/views/notification_view.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <memory>
#include <utility>
#include <vector>

#include "app/API.hpp"
#include "app/attention.hpp"
#include "app/card.hpp"
#include "app/control.hpp"
#include "app/inbox.hpp"
#include "app/island.hpp"
#include "app/modes.hpp"
#include "app/state_manager.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"
#include "backend/wifi/portal.hpp"
#include "backend/app_info.hpp"
#include "backend/notifications/server.hpp"
#include "config/config.hpp"
#include "graphics/image.hpp"
#include "graphics/renderer.hpp"
#include "graphics/text.hpp"
#include "scene/animation.hpp"
#include "utils/worker.hpp"

using namespace std;
using namespace std::chrono;
using Notifications::Message;
using Notifications::Reason;
using Notifications::Urgency;
using Object::Handle;

namespace {

// At rest it is one line, as high as the volume popup. Pointing at it opens the rest.
constexpr float  k_line_height{38.f};
constexpr float  k_line_icon{22.f};
constexpr float  k_line_left{10.f};
constexpr float  k_line_right{16.f};
constexpr float  k_line_title{150.f}; // the most a title may take of it
constexpr float  k_padding{12.f};
constexpr float  k_icon{32.f};
constexpr float  k_icon_round{.25f}; // corner, as a share of the side
constexpr float  k_icon_start{.6f}; // it opens from this scale
constexpr float  k_text_x{k_padding + k_icon + Panel::k_gap};
constexpr float  k_text_width{NotificationView::k_width - k_text_x - Panel::k_padding};
constexpr float  k_title_line{17.f};
constexpr float  k_body_line{17.f};
constexpr size_t k_body_lines{3};
constexpr float  k_text_drift{8.f};
constexpr float  k_text_delay{Timings::k_content_in_delay + 60.f};
constexpr float  k_button_height{28.f};
constexpr float  k_push_away{40.f}; // how far to the right it has to be pushed

constexpr milliseconds k_hold{5s};
constexpr milliseconds k_hold_busy{3s}; // more are waiting
constexpr milliseconds k_hold_max{10s};
constexpr milliseconds k_reading{1500ms}; // once the pointer has left

Object::Context* const    context{&Card::get_scene()};
NotificationView::Fonts  fonts{};
Notifications::Queue     waiting{};
optional<Message>        current{};
vector<string>           lines{};   // the text as it is broken
string                   line_title{}, line_body{}; // the same on one line
float                    line_width{};
bool                     has_more{}; // than the line can show
bool                     is_open{};
shared_ptr<const Image::Pixels> picture{};
Handle                   content{};
Handle                   icon_box{};
float                    grab_x{}; // where the push began
Timer::EventHandle       end_timer{};
Utils::Worker            worker{};

void show_next();

void build(Handle bg);

void plan_end();

void load_picture(Message& message);

bool is_showing() {
	return static_cast<bool>(content);
}

// ---- The text ---------------------------------------------------------------

float get_text_width(string_view text) {
	return Text::draw(text, fonts.body_).advance_x_;
}

/// @brief Returns where the text may be cut at the latest to fit a line: at a space, else between two characters.
size_t find_break(string_view text) {
	vector<size_t> ends{}; // of every character
	for(size_t i{1}; i <= text.size(); ++i)
		if(i == text.size() || (static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
			ends.push_back(i);
	const auto fits = [text](size_t end) { return get_text_width(text.substr(0, end)) <= k_text_width; };
	const auto over{ranges::partition_point(ends, fits)};
	if(over == ends.begin())
		return ends.empty() ? 0 : ends.front();
	const size_t last{*prev(over)};
	// Chinese and Japanese break anywhere: their characters start at E3 in UTF-8. Others only where no space is left.
	const bool is_dense{last < text.size() && static_cast<unsigned char>(text[last]) >= 0xE3};
	if(const size_t space{text.rfind(' ', last)}; !is_dense && space != string_view::npos && space > 0)
		return space;
	return last;
}

/// @brief Breaks a paragraph between words; the last line takes the rest and ends in an ellipsis.
vector<string> break_lines(string_view text) {
	vector<string> out{};
	while(!text.empty() && out.size() + 1 < k_body_lines) {
		if(get_text_width(text) <= k_text_width)
			break;
		const size_t end{find_break(text)};
		out.emplace_back(text.substr(0, end));
		text.remove_prefix(end);
		if(text.starts_with(' '))
			text.remove_prefix(1);
	}
	if(!text.empty())
		out.push_back(Widgets::elide(text, fonts.body_, k_text_width));
	return out;
}

float get_text_height() {
	return (current->title_.empty() ? 0.f : k_title_line) + static_cast<float>(lines.size()) * k_body_line;
}

void prepare(Message message) {
	current = std::move(message);
	lines   = break_lines(current->body_);
	picture = Inbox::find_picture(current->id_);

	const float left{k_line_left + k_line_icon + Panel::k_gap_small};
	const float space{NotificationView::k_width - left - k_line_right};
	string      body{current->body_};
	ranges::replace(body, '\n', ' ');
	const auto width_of = [](string_view text, FontHandle font) { return text.empty() ? 0.f : ceil(Text::draw(text, font).advance_x_); };
	line_title = Widgets::elide(current->title_, fonts.title_, body.empty() ? space : k_line_title);
	const float title_width{width_of(line_title, fonts.title_)};
	const float gap{line_title.empty() || body.empty() ? 0.f : Panel::k_gap_small};
	line_body  = Widgets::elide(body, fonts.body_, space - title_width - gap);
	line_width = min(left + title_width + gap + width_of(line_body, fonts.body_) + k_line_right, NotificationView::k_width);
	has_more   = !current->actions_.empty() || line_title != current->title_ || line_body != body;
	is_open    = has_more && current->urgency_ == Urgency::Critical;
}

// ---- The size ---------------------------------------------------------------

float get_width() {
	return is_open || !current ? NotificationView::k_width : line_width;
}

float get_height() {
	if(!current || !is_open)
		return k_line_height;
	const float actions{current->actions_.empty() ? 0.f : Panel::k_gap + k_button_height};
	return 2.f * k_padding + max(k_icon, get_text_height()) + actions;
}

float get_radius() {
	return min(Panel::k_radius, get_height() / 2.f);
}

// ---- The queue --------------------------------------------------------------

void close_all(const vector<uint32_t>& ids) {
	for(const uint32_t id : ids)
		Notifications::close(id, Reason::Expired);
}

void leave() {
	if(!is_showing())
		return;
	if(waiting.is_empty())
		Card::close(); // it slides out with the text in it
	else
		show_next();
}

void finish(Reason reason) {
	if(!current)
		return;
	Notifications::close(current->id_, reason);
	current.reset();
	picture = {};
	leave();
}

void on_end() {
	end_timer = {};
	// Whoever points at it is still reading.
	if(context->get_hovered()) {
		end_timer = Api::push_event(k_reading, on_end, 0.f);
		return;
	}
	finish(Reason::Expired);
}

void show() {
	NotificationView::stop();
	build(Card::open(get_width(), get_height(), get_radius(), current->urgency_ == Urgency::Critical));
	plan_end();
	Island::request_redraw(true);
}

void show_next() {
	if(!waiting.is_empty()) {
		prepare(*waiting.pop());
		show();
	}
}

void on_message(Message message) {
	if(message.id_ != Notifications::k_own_id)
		Attention::add_app(message.app_id_, message.app_);
	Inbox::add(message);
	load_picture(message);
	// A film or a game on the only monitor is as good as Silent; the workspace is marked either way.
	if((Modes::is_silent() || StateManager::is_put_away()) && message.urgency_ != Urgency::Critical) {
		Notifications::close(message.id_, Reason::Expired);
		return;
	}
	if(current && Notifications::is_replacement(*current, message)) {
		if(current->id_ != message.id_)
			Notifications::close(current->id_, Reason::Expired);
		prepare(std::move(message));
		show();
		return;
	}
	if(const auto dropped{waiting.push(std::move(message), Notifications::Clock::now())})
		Notifications::close(*dropped, Reason::Expired);
	if(!current)
		show_next();
}

void on_withdrawn(uint32_t id) {
	Inbox::remove(id);
	if(current && current->id_ == id)
		finish(Reason::Withdrawn);
	else if(waiting.remove(id))
		Notifications::close(id, Reason::Withdrawn);
}

void on_portal(bool needs_sign_in) {
	on_withdrawn(Notifications::k_own_id);
	if(needs_sign_in)
		on_message({
			.id_          = Notifications::k_own_id,
			.app_         = "Wi-Fi",
			.title_       = "Sign in to Wi-Fi",
			.body_        = "Click to open its page.",
			.image_       = format("{}/glyph-icons/wifi_3.png", ANGLAND_RESOURCE_DIR),
			.has_default_ = true,
		});
}

// ---- The view ---------------------------------------------------------------

void on_content(const Object::Event& e) {
	if(!current)
		return;
	switch(e.type_) {
		case Object::EventType::HoverEnter:
			if(has_more && !exchange(is_open, true))
				show();
			break;
		case Object::EventType::Click:
			if(e.button_ == Object::Button::Left) {
				if(current->id_ == Notifications::k_own_id) {
					Control::open_sign_in();
				} else {
					if(current->has_default_)
						Notifications::invoke(current->id_, Notifications::k_default_action);
					Attention::focus_app(current->app_id_, current->app_);
				}
			}
			Inbox::remove(current->id_);
			finish(Reason::Dismissed);
			break;
		case Object::EventType::DragStart: grab_x = e.x_ - e.dx_; [[fallthrough]];
		case Object::EventType::Drag: Card::pull(e.x_ - grab_x); break;
		case Object::EventType::DragEnd:
			if(e.x_ - grab_x >= k_push_away)
				finish(Reason::Dismissed);
			else
				Card::release();
			break;
		default: break;
	}
}

void on_action(const Object::Event& e) {
	if(!current || e.tag_ >= current->actions_.size())
		return;
	Notifications::invoke(current->id_, current->actions_[e.tag_].key_);
	Inbox::remove(current->id_);
	finish(Reason::Dismissed);
}

Handle place_line(Handle parent, FontHandle font, const Color& color, string_view text, float y, float height) {
	const Handle h{Widgets::make_text(*context, parent, font, color)};
	context->text(h).set_text(text);
	const Widgets::Ink ink{Widgets::get_ink(font, "H")};
	context->set_pos(h, 0.f, round(y + (height - (ink.bottom_ - ink.top_)) / 2.f - ink.top_));
	return h;
}

void fade_in(Handle h, float delay) {
	context->set_opacity(h, 0.f);
	context->animate(Object::TAnimDesc{
		.h_ = h, .to_ = 1.f, .t_ = Timings::k_content_in, .delay_ = delay, .p_ = Prop::Opacity});
}

float get_icon_size() {
	return is_open ? k_icon : k_line_icon;
}

void show_picture(const Image::Pixels& pixels) {
	const Handle image{context->create_image(content,
		{.frame_ = context->get_frame(icon_box), .radius_ = get_icon_size() * k_icon_round})};
	for(const Object::Axis axis : {Object::Axis::Horizontal, Object::Axis::Vertical})
		context->set_size_mode(image, axis, Object::SizeMode::Fixed);
	context->image(image).set_pixels(pixels.width_, pixels.height_, pixels.format_, pixels.data_, Renderer::get_text_scale());
	fade_in(image, 0.f);
	context->animate(Object::TAnimDesc{
		.h_ = icon_box, .to_ = 0.f, .t_ = Timings::k_content_in, .delay_ = 0.f, .p_ = Prop::Opacity});
	Island::request_redraw(true);
}

// The picture of the message first, then the icon of its app. Reading and scaling them takes a while.
void load_picture(Message& message) {
	const int side{static_cast<int>(lround(k_icon * Renderer::get_text_scale()))};
	worker.post([sent = exchange(message.picture_, {}), id = message.id_, image = message.image_, icon = message.icon_, app_id = message.app_id_,
					app = message.app_, side](const stop_token&) -> Utils::Worker::Finish {
		optional<Image::Pixels> pixels{};
		if(sent)
			pixels = Image::shrink_square(sent->data_, sent->width_, sent->height_, sent->stride_, sent->channels_, side);
		for(const string& name : {image, icon, app_id, app})
			if(!pixels && !name.empty())
				if(const string path{AppInfo::find_icon(name)}; !path.empty())
					pixels = Image::load_square(path.c_str(), side);
		if(!pixels)
			return {};
		return [id, loaded = make_shared<const Image::Pixels>(std::move(*pixels))] {
			Inbox::set_picture(id, loaded);
			if(!current || current->id_ != id)
				return;
			picture = loaded;
			if(is_showing())
				show_picture(*loaded);
		};
	});
}

void build_icon(float x, float y) {
	const float size{get_icon_size()};
	icon_box = context->create_rect(content,
		{.frame_ = {x, y, size, size}, .color_ = Panel::k_fill_hover, .radius_ = size * k_icon_round});
	context->set_layout(icon_box, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	Panel::make_icon(*context, icon_box, "bell_on", size * .55f, Panel::k_primary);
	context->set_scale(icon_box, k_icon_start);
	context->animate(Object::SAnimDesc{
		.h_ = icon_box, .to_ = 1.f, .s_ = Springs::k_expand, .delay_ = Timings::k_content_in_delay, .p_ = Prop::Scale});
}

Handle build_text(float x, float y, float width, float height) {
	const Handle text{context->create_group(content, {.x_ = x - k_text_drift, .y_ = y, .width_ = width, .height_ = height})};
	fade_in(text, k_text_delay);
	context->animate(Object::SAnimDesc{.h_ = text, .to_ = x, .s_ = Springs::k_smooth, .delay_ = k_text_delay, .p_ = Prop::X});
	return text;
}

void build_line() {
	build_icon(k_line_left, (k_line_height - k_line_icon) / 2.f);
	const float  left{k_line_left + k_line_icon + Panel::k_gap_small};
	const Handle text{build_text(left, 0.f, line_width - left, k_line_height)};
	float        x{};
	if(!line_title.empty()) {
		place_line(text, fonts.title_, Panel::k_primary, line_title, 0.f, k_line_height);
		x = ceil(Text::draw(line_title, fonts.title_).advance_x_) + Panel::k_gap_small;
	}
	if(!line_body.empty())
		context->set_prop(place_line(text, fonts.body_, Panel::k_secondary, line_body, 0.f, k_line_height), Prop::X, x);
}

void build(Handle bg) {
	const float height{get_height()};
	content = context->create_group(bg, {.width_ = get_width(), .height_ = height});
	context->on(content,
		Object::EventType::Click | Object::EventType::DragStart | Object::EventType::Drag | Object::EventType::DragEnd |
			Object::EventType::HoverEnter,
		on_content);
	if(!is_open) {
		build_line();
		if(picture)
			show_picture(*picture);
		return;
	}

	const float text_height{get_text_height()};
	const float block{max(k_icon, text_height)};
	build_icon(k_padding, k_padding);
	const Handle text{build_text(k_text_x, k_padding + round((block - text_height) / 2.f), k_text_width, text_height)};
	float        y{};
	if(!current->title_.empty()) {
		place_line(text, fonts.title_, Panel::k_primary, Widgets::elide(current->title_, fonts.title_, k_text_width), y, k_title_line);
		y += k_title_line;
	}
	for(const string& line : lines) {
		place_line(text, fonts.body_, Panel::k_secondary, line, y, k_body_line);
		y += k_body_line;
	}

	const auto count{static_cast<float>(current->actions_.size())};
	const float width{(NotificationView::k_width - 2.f * k_padding - (count - 1.f) * Panel::k_gap_small) / max(count, 1.f)};
	for(size_t i{}; i < current->actions_.size(); ++i) {
		const Handle button{Panel::make_button(*context, content,
			{k_padding + static_cast<float>(i) * (width + Panel::k_gap_small), height - k_padding - k_button_height, width, k_button_height},
			k_button_height / 2.f, Panel::Style::Filled, on_action, static_cast<uint32_t>(i))};
		context->text(Widgets::make_text(*context, button, fonts.body_, Panel::k_primary))
			.set_text(Widgets::elide(current->actions_[i].label_, fonts.body_, width - Panel::k_padding));
	}
	if(picture)
		show_picture(*picture);
}

void plan_end() {
	if(current->urgency_ == Urgency::Critical)
		return;
	const milliseconds usual{waiting.is_empty() ? k_hold : k_hold_busy};
	end_timer = Api::push_event(current->timeout_ > 0ms ? clamp(current->timeout_, k_hold_busy, k_hold_max) : usual, on_end, 0.f);
}

}

namespace NotificationView {

void init(const Fonts& arg_fonts) {
	fonts = arg_fonts;
	apply_config();
	Wifi::Portal::start(on_portal);
}

void apply_config() {
	if(Config::get_config().notifications) {
		Notifications::start({.on_message_ = on_message, .on_withdrawn_ = on_withdrawn});
		return;
	}
	close_all(waiting.clear());
	finish(Reason::Expired);
	Notifications::stop();
}

void shutdown() {
	Wifi::Portal::stop();
	close_all(waiting.clear());
	if(current)
		Notifications::close(current->id_, Reason::Expired);
	stop();
	current.reset();
	Notifications::stop();
	worker.stop();
}

void stop() {
	Api::cancel_event(end_timer);
	end_timer = {};
	if(content)
		context->destroy(content);
	content  = {};
	icon_box = {};
}

int get_fd() {
	return worker.get_fd();
}

void process() {
	worker.process();
}

}
