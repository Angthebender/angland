#include "app/views/notification_view.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/API.hpp"
#include "app/attention.hpp"
#include "app/island.hpp"
#include "app/modes.hpp"
#include "app/state_manager.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"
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
constexpr float  k_push_away{12.f}; // how far up it has to be pushed

constexpr milliseconds k_hold{5s};
constexpr milliseconds k_hold_busy{3s}; // more are waiting
constexpr milliseconds k_hold_max{10s};
constexpr milliseconds k_reading{1500ms}; // once the pointer has left
constexpr auto         k_pause{300ms};    // the pill comes to rest before it opens again
constexpr auto         k_retry{500ms};    // while a finger holds the pill

Object::Context*         context{};
NotificationView::Fonts  fonts{};
Notifications::Queue     waiting{};
optional<Message>        current{};
unsigned                 version{}; // of what is shown; a picture for an earlier one comes too late
vector<string>           lines{};   // the text as it is broken
string                   line_title{}, line_body{}; // the same on one line
float                    line_width{};
bool                     has_more{}; // than the line can show
bool                     is_open{};
Image::Pixels            picture{}; // kept while the message is shown, which may be built more than once
Handle                   content{};
Handle                   icon_box{};
float                    grab_y{}; // where the push began
Timer::EventHandle       end_timer{};
Timer::EventHandle       next_timer{};
Utils::Worker            worker{};

void show_next();

bool is_showing() {
	return static_cast<bool>(content);
}

// ---- The text ---------------------------------------------------------------

float get_text_width(string_view text) {
	return Text::draw(text, fonts.body_).advance_x_;
}

/// @brief Breaks a paragraph between words; the last line takes the rest and ends in an ellipsis.
vector<string> break_lines(string_view text) {
	vector<string> out{};
	while(!text.empty() && out.size() + 1 < k_body_lines) {
		if(get_text_width(text) <= k_text_width)
			break;
		size_t end{};
		for(size_t next{text.find(' ')}; next != string_view::npos; next = text.find(' ', next + 1)) {
			if(get_text_width(text.substr(0, next)) > k_text_width)
				break;
			end = next;
		}
		if(end == 0)
			break; // one long word, or a language without spaces
		out.emplace_back(text.substr(0, end));
		text.remove_prefix(end + 1);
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
	picture = {};
	++version;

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

// ---- The queue --------------------------------------------------------------

void close_all(const vector<uint32_t>& ids) {
	for(const uint32_t id : ids)
		Notifications::close(id, Reason::Expired);
}

void leave() {
	if(!is_showing() || Island::get_state() != StateType::Notification)
		return;
	if(waiting.is_empty())
		StateManager::end_notice();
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

void on_next_timer() {
	next_timer = {};
	if(!is_showing())
		show_next();
}

void plan_next(microseconds after) {
	Api::cancel_event(next_timer);
	next_timer = Api::push_event(after, on_next_timer, 0.f);
}

// A panel, a HUD or another alert come first. on_rest() says when they are done.
void show_next() {
	if(!current && waiting.is_empty())
		return;
	const StateType state{Island::get_state()};
	if(!StateManager::is_hidden() && (Island::get_island().current_priority_ > Island::k_priority_sys_info ||
			state == StateType::Osd || state == StateType::Device))
		return;
	if(context->is_dragging()) {
		plan_next(k_retry);
		return;
	}
	if(!current) // else a HUD took the pill away from it
		prepare(*waiting.pop());
	StateManager::show_notice(current->urgency_ == Urgency::Critical);
}

void on_message(Message message) {
	Attention::add_app(message.app_id_, message.app_);
	// A film or a game on the only monitor is as good as Silent; the workspace is marked either way.
	if((Modes::is_silent() || StateManager::is_put_away()) && message.urgency_ != Urgency::Critical) {
		Notifications::close(message.id_, Reason::Expired);
		return;
	}
	if(current && Notifications::is_replacement(*current, message)) {
		if(current->id_ != message.id_)
			Notifications::close(current->id_, Reason::Expired);
		prepare(std::move(message));
		if(is_showing())
			StateManager::switch_state(StateType::Notification);
		return;
	}
	if(const auto dropped{waiting.push(std::move(message), Notifications::Clock::now())})
		Notifications::close(*dropped, Reason::Expired);
	if(!is_showing() && next_timer == Timer::EventHandle{})
		show_next();
}

void on_withdrawn(uint32_t id) {
	if(current && current->id_ == id)
		finish(Reason::Withdrawn);
	else if(waiting.remove(id))
		Notifications::close(id, Reason::Withdrawn);
}

// ---- The view ---------------------------------------------------------------

void on_content(const Object::Event& e) {
	if(!current)
		return;
	switch(e.type_) {
		case Object::EventType::HoverEnter:
			if(has_more && !exchange(is_open, true))
				StateManager::switch_state(StateType::Notification);
			break;
		case Object::EventType::Click:
			if(e.button_ == Object::Button::Left) {
				if(current->has_default_)
					Notifications::invoke(current->id_, Notifications::k_default_action);
				Attention::focus_app(current->app_id_, current->app_);
			}
			finish(Reason::Dismissed);
			break;
		case Object::EventType::DragStart: grab_y = e.y_ - e.dy_; [[fallthrough]];
		case Object::EventType::Drag:
			context->cancel_animation(content, Prop::Y);
			context->set_prop(content, Prop::Y, min(e.y_ - grab_y, 0.f));
			Island::request_redraw(true);
			break;
		case Object::EventType::DragEnd:
			if(e.y_ - grab_y <= -k_push_away) {
				finish(Reason::Dismissed);
				break;
			}
			context->animate(Object::SAnimDesc{.h_ = content, .to_ = 0.f, .s_ = Springs::k_expand, .delay_ = 0.f, .p_ = Prop::Y});
			break;
		default: break;
	}
}

void on_action(const Object::Event& e) {
	if(!current || e.tag_ >= current->actions_.size())
		return;
	Notifications::invoke(current->id_, current->actions_[e.tag_].key_);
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
void load_picture() {
	if(!picture.data_.empty()) {
		show_picture(picture);
		return;
	}
	const int side{static_cast<int>(lround(k_icon * Renderer::get_text_scale()))};
	worker.post([sent = exchange(current->picture_, {}), image = current->image_, icon = current->icon_, app_id = current->app_id_,
					app = current->app_, side, shown = version](const stop_token&) -> Utils::Worker::Finish {
		optional<Image::Pixels> pixels{};
		if(sent)
			pixels = Image::shrink_square(sent->data_, sent->width_, sent->height_, sent->stride_, sent->channels_, side);
		for(const string& name : {image, icon, app_id, app})
			if(!pixels && !name.empty())
				if(const string path{AppInfo::find_icon(name)}; !path.empty())
					pixels = Image::load_square(path.c_str(), side);
		if(!pixels)
			return {};
		return [pixels = std::move(*pixels), shown]() mutable {
			if(shown != version)
				return;
			picture = std::move(pixels);
			if(is_showing())
				show_picture(picture);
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
	const float height{NotificationView::get_height()};
	content = context->create_group(bg, {.width_ = NotificationView::get_width(), .height_ = height});
	context->on(content,
		Object::EventType::Click | Object::EventType::DragStart | Object::EventType::Drag | Object::EventType::DragEnd |
			Object::EventType::HoverEnter,
		on_content);
	if(!is_open) {
		build_line();
		load_picture();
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
	load_picture();
}

void plan_end() {
	if(current->urgency_ == Urgency::Critical)
		return;
	const milliseconds usual{waiting.is_empty() ? k_hold : k_hold_busy};
	end_timer = Api::push_event(current->timeout_ > 0ms ? clamp(current->timeout_, k_hold_busy, k_hold_max) : usual, on_end, 0.f);
}

}

namespace NotificationView {

void init(Object::Context& ctx, const Fonts& arg_fonts) {
	context = &ctx;
	fonts   = arg_fonts;
	apply_config();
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
	Api::cancel_event(next_timer);
	next_timer = {};
	close_all(waiting.clear());
	if(current)
		Notifications::close(current->id_, Reason::Expired);
	stop();
	current.reset();
	Notifications::stop();
	worker.stop();
}

void start(Handle bg) {
	stop();
	if(!bg || !current)
		return;
	context->clear_layout(bg);
	build(bg);
	plan_end();
}

void stop() {
	Api::cancel_event(end_timer);
	end_timer = {};
	if(content)
		context->destroy(content);
	content  = {};
	icon_box = {};
}

void on_rest() {
	close_all(waiting.drop_old(Notifications::Clock::now()));
	if(current || !waiting.is_empty())
		plan_next(k_pause);
}

float get_width() {
	return is_open || !current ? k_width : line_width;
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

int get_fd() {
	return worker.get_fd();
}

void process() {
	worker.process();
}

}
