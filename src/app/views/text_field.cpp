#include "text_field.hpp"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>

#include <xkbcommon/xkbcommon-keysyms.h>

#include "app/views/panel.hpp"
#include "widgets.hpp"
#include "backend/wayland.hpp"
#include "graphics/text.hpp"
#include "utils/memory.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr Color k_background{1.f, 1.f, 1.f, .1f};
constexpr Color k_placeholder{1.f, 1.f, 1.f, .35f};

constexpr float k_inset{14.f};
constexpr float k_dot{7.f};
constexpr float k_dot_step{11.f};
constexpr float k_caret_width{1.5f};
constexpr float k_caret_height{18.f};
constexpr float k_eye{18.f};
constexpr float k_eye_button{30.f};
constexpr float k_eye_inset{(TextField::k_height - k_eye_button) / 2.f};
constexpr Color k_selection{"#0A84FF73"};

bool is_continuation(char c) {
	return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

size_t next_char(string_view s, size_t at) {
	if(at < s.size())
		++at;
	while(at < s.size() && is_continuation(s[at]))
		++at;
	return at;
}

size_t previous_char(string_view s, size_t at) {
	if(at > 0)
		--at;
	while(at > 0 && is_continuation(s[at]))
		--at;
	return at;
}

/// @brief Returns the width the text has: the eye takes its place from it.
float get_room(const TextField::Desc& desc) {
	return desc.width_ - k_inset - (desc.is_password_ ? k_eye_button + 2.f * k_eye_inset : k_inset);
}

size_t count_chars(string_view s) {
	return static_cast<size_t>(ranges::count_if(s, [](char c) { return !is_continuation(c); }));
}

}

TextField::~TextField() {
	wipe();
}

void TextField::start(Object::Context& ctx, Handle parent, const Desc& desc) {
	stop();
	ctx_  = &ctx;
	desc_ = desc;
	// Never reallocates while typing, which would leave unwiped copies of a password behind.
	text_.reserve(desc.max_length_);

	box_ = ctx.create_rect(parent,
		Object::RectDesc{
			.frame_  = {.width_ = desc.width_, .height_ = k_height},
			.color_  = k_background,
			.radius_ = desc.radius_,
		});
	ctx.on_click(box_, Object::EventCallback::bind<&TextField::on_click>(*this));
	ctx.on(box_, Object::EventType::HoverEnter, Object::EventCallback{[](const Object::Event&) { Wayland::set_text_pointer(true); }});
	ctx.on(box_, Object::EventType::HoverLeave, Object::EventCallback{[](const Object::Event&) { Wayland::set_text_pointer(false); }});
	ctx.on_key(box_, Object::KeyCallback::bind<&TextField::on_key>(*this));

	view_ = ctx.create_group(box_,
		{.x_ = k_inset, .y_ = 0.f, .width_ = get_room(desc), .height_ = k_height});
	ctx.set_clip(view_, true);
	line_ = ctx.create_group(view_, {.width_ = desc.width_, .height_ = k_height});
	selection_ = ctx.create_rect(line_,
		Object::RectDesc{
			.frame_  = {.y_ = (k_height - k_caret_height) / 2.f - 2.f, .height_ = k_caret_height + 4.f},
			.color_  = k_selection,
			.radius_ = 4.f,
		});

	const auto make_label = [&](const Color& color) {
		const Text::Metrics m{Text::get_metrics(desc.font_)};
		const Handle        h{Widgets::make_text(ctx, line_, desc.font_, color)};
		ctx.set_pos(h, 0.f, (k_height - m.ascender_ - m.descender_) / 2.f);
		return h;
	};
	placeholder_ = make_label(k_placeholder);
	ctx.text(placeholder_).set_text(desc.placeholder_);
	label_ = make_label(Panel::k_primary);
	hint_  = make_label(Panel::k_tertiary);
	if(desc.is_password_) {
		eye_ = Panel::make_button(ctx,
			box_,
			{.x_ = desc.width_ - k_eye_button - k_eye_inset, .y_ = k_eye_inset, .width_ = k_eye_button, .height_ = k_eye_button},
			k_eye_button / 2.f,
			Panel::Style::Plain,
			Object::EventCallback::bind<&TextField::on_eye>(*this));
		Panel::make_icon(ctx, eye_, "eye", k_eye, Panel::k_secondary);
	}

	caret_node_ = ctx.create_rect(line_,
		Object::RectDesc{
			.frame_  = {.y_ = (k_height - k_caret_height) / 2.f, .width_ = k_caret_width, .height_ = k_caret_height},
			.color_  = Panel::k_primary,
			.radius_ = k_caret_width / 2.f,
		});

	focus();
	text_  = desc.text_.substr(0, desc.max_length_);
	caret_ = text_.size();
	refresh();
}

void TextField::stop() {
	if(!ctx_)
		return;
	if(focused_ == this)
		focused_ = nullptr;
	drop_revealed();
	if(ctx_->get_hovered() == box_)
		Wayland::set_text_pointer(false);
	ctx_->destroy(box_);
	wipe();
	Utils::release(text_);
	Utils::release(dots_);
	caret_ = 0;
	desc_  = {};
	box_ = view_ = line_ = label_ = placeholder_ = caret_node_ = selection_ = eye_ = hint_ = {};
	is_selected_ = is_revealed_ = false;
	ctx_ = nullptr;
}

void TextField::wipe() {
	// Erased characters linger past the end, so the whole buffer is cleared.
	text_.resize(text_.capacity());
	explicit_bzero(text_.data(), text_.size());
	text_.clear();
}

void TextField::on_click([[maybe_unused]] const Object::Event& e) {
	is_selected_ = false;
	focus();
	refresh();
}

void TextField::on_eye([[maybe_unused]] const Object::Event& e) {
	is_revealed_ = !is_revealed_;
	if(!is_revealed_)
		drop_revealed();
	for(const Handle icon : ctx_->children(eye_))
		Panel::upload(*ctx_, icon, is_revealed_ ? "glyph-icons/eye_off" : "glyph-icons/eye", k_eye);
	focus();
	refresh();
}

void TextField::drop_revealed() {
	if(!desc_.is_password_ || !label_)
		return;
	// The node keeps its buffer, so the text is written over before it goes.
	ctx_->text(label_).set_text(string(text_.size(), ' '));
	ctx_->text(label_).set_text({});
}

void TextField::set_text(string_view text) {
	if(!ctx_ || text.size() > desc_.max_length_)
		return;
	text_        = text;
	caret_       = text_.size();
	is_selected_ = false;
	refresh();
	if(desc_.on_change_)
		desc_.on_change_();
}

void TextField::set_hint(string_view hint) {
	if(!ctx_)
		return;
	ctx_->text(hint_).set_text(hint);
	refresh();
}

void TextField::select_all() {
	if(!ctx_ || text_.empty())
		return;
	is_selected_ = true;
	caret_       = text_.size();
	refresh();
}

bool TextField::erase_selection() {
	if(!exchange(is_selected_, false))
		return false;
	erase(0, text_.size());
	return true;
}

void TextField::focus() {
	if(!ctx_)
		return;
	// Only the field that gets the keys has a caret.
	if(focused_ && focused_ != this)
		focused_->ctx_->set_visible(focused_->caret_node_, false);
	focused_ = this;
	ctx_->set_visible(caret_node_, true);
	ctx_->set_focus(box_);
}

bool TextField::is_focused() const {
	return ctx_ && ctx_->get_focus() == box_;
}

bool TextField::on_key(const Object::KeyEvent& e) {
	if(desc_.on_key_ && desc_.on_key_(e))
		return true;
	switch(e.keysym_) {
		case XKB_KEY_Tab:
		case XKB_KEY_ISO_Left_Tab:
			if(!desc_.on_tab_)
				return false;
			desc_.on_tab_();
			return true;
		case XKB_KEY_Escape:
			if(!desc_.on_cancel_)
				return false;
			if(!e.is_repeat_)
				desc_.on_cancel_();
			return true;
		case XKB_KEY_Return:
		case XKB_KEY_KP_Enter:
			if(!e.is_repeat_ && desc_.on_submit_)
				desc_.on_submit_(text_);
			return true;
		case XKB_KEY_BackSpace:
			if(erase_selection())
				return true;
			erase(previous_char(text_, caret_), caret_);
			return true;
		case XKB_KEY_Delete:
		case XKB_KEY_KP_Delete:
			if(erase_selection())
				return true;
			erase(caret_, next_char(text_, caret_));
			return true;
		case XKB_KEY_Left:
		case XKB_KEY_KP_Left:
			caret_ = previous_char(text_, caret_);
			break;
		case XKB_KEY_Right:
		case XKB_KEY_KP_Right:
			caret_ = next_char(text_, caret_);
			break;
		case XKB_KEY_Home:
		case XKB_KEY_KP_Home:
			caret_ = 0;
			break;
		case XKB_KEY_End:
		case XKB_KEY_KP_End:
			caret_ = text_.size();
			break;
		case XKB_KEY_a:
			if(e.is_ctrl_ && !e.is_alt_ && !e.is_super_) {
				select_all();
				return true;
			}
			[[fallthrough]];
		default:
			if(e.text_.empty() || e.is_ctrl_ || e.is_alt_ || e.is_super_)
				return false;
			erase_selection();
			insert(e.text_);
			return true;
	}
	is_selected_ = false;
	refresh();
	return true;
}

void TextField::insert(string_view s) {
	if(text_.size() + s.size() > desc_.max_length_)
		return;
	text_.insert(caret_, s);
	caret_ += s.size();
	refresh();
	if(desc_.on_change_)
		desc_.on_change_();
}

void TextField::erase(size_t from, size_t to) {
	if(from == to)
		return;
	text_.erase(from, to - from);
	caret_ = from;
	refresh();
	if(desc_.on_change_)
		desc_.on_change_();
}

float TextField::refresh_dots() {
	const size_t count{count_chars(text_)};
	while(dots_.size() > count) {
		ctx_->destroy(dots_.back());
		dots_.pop_back();
	}
	while(dots_.size() < count)
		dots_.push_back(ctx_->create_rect(line_,
			Object::RectDesc{
				.frame_ =
					{
						.x_      = static_cast<float>(dots_.size()) * k_dot_step + (k_dot_step - k_dot) / 2.f,
						.y_      = (k_height - k_dot) / 2.f,
						.width_  = k_dot,
						.height_ = k_dot,
					},
				.color_  = Panel::k_primary,
				.radius_ = k_dot / 2.f,
			}));
	return static_cast<float>(count_chars(string_view{text_}.substr(0, caret_))) * k_dot_step;
}

float TextField::refresh_text() {
	ctx_->text(label_).set_text(text_);
	return caret_ == 0 ? 0.f : Text::draw(string_view{text_}.substr(0, caret_), desc_.font_).advance_x_;
}

void TextField::refresh() {
	const bool  is_text{!desc_.is_password_ || is_revealed_};
	const float x{is_text ? refresh_text() : refresh_dots()};
	if(is_text)
		for(const Handle dot : exchange(dots_, {}))
			ctx_->destroy(dot);
	ctx_->set_visible(selection_, is_selected_);
	ctx_->set_visible(caret_node_, focused_ == this && !is_selected_);
	ctx_->set_size(selection_, x, k_caret_height + 4.f);
	ctx_->set_visible(placeholder_, text_.empty());
	ctx_->set_pos(caret_node_, x, (k_height - k_caret_height) / 2.f);
	// Scrolls just enough to keep the caret in view.
	const float room{get_room(desc_) - k_caret_width};
	const float offset{-ctx_->get_frame(line_).x_};
	float       end{x}; // what should be in sight, together with the hint if there is one
	if(const float width{hint_ && !desc_.is_password_ ? ctx_->text(hint_).get_texture_width() : 0.f}; width > 0.f) {
		const float text_end{caret_ == text_.size() ? x : Text::draw(text_, desc_.font_).advance_x_};
		ctx_->set_pos(hint_, text_end, ctx_->get_frame(label_).y_);
		if(caret_ == text_.size())
			end += min(width, room);
	}
	ctx_->set_pos(line_, -clamp(offset, max(0.f, end - room), max(x, end - room)), 0.f);
}
