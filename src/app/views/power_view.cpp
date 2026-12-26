#include "app/views/power_view.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

#include <xkbcommon/xkbcommon-keysyms.h>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/views/widgets.hpp"
#include "backend/screens.hpp"
#include "backend/session/session.hpp"
#include "backend/timer.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

struct Choice {
	string_view               name_{};
	string_view               icon_{};
	optional<Session::Action> action_{}; // none for the black screen
	bool                      loses_work_{}; // so it takes a second press
};

constexpr array k_choices{
	Choice{"Black Screen", "screen_off", nullopt, false},
	Choice{"Sleep", "moon_on", Session::Action::Sleep, false},
	Choice{"Hibernate", "snow", Session::Action::Hibernate, false},
	Choice{"Restart", "restart", Session::Action::Restart, true},
	Choice{"Shut Down", "power", Session::Action::ShutDown, true},
};

constexpr float k_circle{52.f};
constexpr float k_icon{24.f};
constexpr float k_cell{Panel::k_content / static_cast<float>(k_choices.size())};
constexpr float k_ring_gap{3.f};
constexpr float k_ring{2.f};
constexpr float k_faint{.35f};
constexpr auto  k_offer_time{4s};         // how long the second press counts
constexpr auto  k_double_click{milliseconds{350}}; // a second press sooner than this was not a decision
constexpr auto  k_wake_time{milliseconds{400}};    // the key or click that woke the monitors does nothing else

struct Button {
	Handle circle_{};
	Handle label_{};
};

Object::Context*               context{};
Handle                         content{};
Handle                         ring{}; // around the one the keys are on
array<Button, k_choices.size()> buttons{};
optional<size_t>               selected{};
optional<size_t>               armed{};
steady_clock::time_point       armed_at{};
bool                           is_busy{}; // something is under way
Timer::EventHandle             timer{};
void (*on_leave)(){};

bool is_possible(size_t index) {
	const auto& action{k_choices[index].action_};
	return action ? Session::can(*action) : Screens::can_darken();
}

void show_label(size_t index, string_view text, const Color& color) {
	context->text(buttons[index].label_).set_text(text).set_color(color);
}

void refresh() {
	for(size_t i{}; i < k_choices.size(); ++i)
		context->set_opacity(buttons[i].circle_, is_possible(i) ? 1.f : k_faint);
	Island::request_redraw(true);
}

// Everything looks as it did before the last press.
void settle() {
	Api::cancel_event(timer);
	timer = {};
	armed.reset();
	for(size_t i{}; i < k_choices.size(); ++i) {
		Panel::set_on(*context, buttons[i].circle_, false, true);
		show_label(i, k_choices[i].name_, Panel::k_secondary);
	}
	Island::request_redraw(true);
}

void on_timeout() {
	timer = {};
	settle();
}

void tell(size_t index, string_view text) {
	settle();
	show_label(index, text, Panel::k_primary);
	timer = Api::push_event(duration_cast<microseconds>(k_offer_time), on_timeout, 0.f);
}

void on_awake() {
	Api::cancel_event(timer);
	timer = Api::push_event(duration_cast<microseconds>(k_wake_time), [] {
		timer = {};
		on_leave();
	}, 0.f);
}

template<size_t... I>
constexpr auto make_results(index_sequence<I...>) {
	return array<void (*)(bool), sizeof...(I)>{[](bool is_ok) {
		is_busy = false;
		if(is_ok)
			on_leave();
		else
			tell(I, "Refused");
	}...};
}
constexpr auto k_results{make_results(make_index_sequence<k_choices.size()>{})};

void run(size_t index) {
	settle();
	is_busy = true;
	Panel::set_on(*context, buttons[index].circle_, true, true);
	show_label(index, k_choices[index].name_, Panel::k_primary);
	if(const auto& action{k_choices[index].action_})
		Session::run(*action, k_results[index]);
	else
		Screens::darken();
}

void press(size_t index) {
	if(is_busy)
		return;
	if(!is_possible(index))
		return tell(index, "Not available");
	const auto now{steady_clock::now()};
	if(k_choices[index].loses_work_ && armed != index) {
		settle();
		armed    = index;
		armed_at = now;
		Panel::set_color(*context, buttons[index].circle_, Panel::k_red, true);
		show_label(index, "Confirm", Panel::k_primary);
		timer = Api::push_event(duration_cast<microseconds>(k_offer_time), on_timeout, 0.f);
		Island::request_redraw(true);
		return;
	}
	if(armed == index && now - armed_at < k_double_click)
		return;
	run(index);
}

void select(size_t index) {
	if(armed && armed != index)
		settle();
	const float x{(static_cast<float>(index) + .5f) * k_cell - k_circle / 2.f - k_ring_gap - k_ring};
	const bool  is_new{!exchange(selected, index)};
	context->set_visible(ring, true);
	Widgets::move_to(*context, ring, Prop::X, Panel::k_padding + x, !is_new);
	Island::request_redraw(true);
}

bool on_key(const Object::KeyEvent& e) {
	if(e.keysym_ == XKB_KEY_Escape)
		return false; // closes the page, and takes back what has not happened yet
	if(is_busy)
		return true;
	constexpr size_t k_last{k_choices.size() - 1};
	switch(e.keysym_) {
		case XKB_KEY_Left:
		case XKB_KEY_ISO_Left_Tab:
			select(!selected ? k_last : *selected == 0 ? k_last : *selected - 1);
			return true;
		case XKB_KEY_Right:
		case XKB_KEY_Tab:
			select(!selected || *selected == k_last ? 0 : *selected + 1);
			return true;
		case XKB_KEY_Return:
		case XKB_KEY_KP_Enter:
		case XKB_KEY_space:
			if(selected && !e.is_repeat_)
				press(*selected);
			return true;
		default:
			return false;
	}
}

}

namespace PowerView {

void start(Object::Context& ctx, Handle page, FontHandle caption, void (*arg_on_leave)()) {
	stop();
	context  = &ctx;
	on_leave = arg_on_leave;
	content  = ctx.create_group(page, {.width_ = k_width, .height_ = k_height});
	ctx.on_key(content, on_key);
	ctx.set_focus(content);

	const Handle row{ctx.create_group(content, {.x_ = Panel::k_padding, .y_ = Panel::k_padding, .width_ = Panel::k_content, .height_ = k_height - 2.f * Panel::k_padding})};
	ctx.set_clickable(row, true); // a near miss does nothing, rather than close the page
	ctx.set_layout(row, {.spacing_ = 0.f});
	for(size_t i{}; i < k_choices.size(); ++i) {
		const Handle cell{ctx.create_group(row, {.width_ = k_cell, .height_ = k_height - 2.f * Panel::k_padding})};
		ctx.set_layout(cell, {.spacing_ = Panel::k_gap_small, .dir_ = Object::Direction::Column, .align_ = Object::Alignment::Center});
		buttons[i].circle_ = Panel::make_button(ctx, cell, {.width_ = k_circle, .height_ = k_circle}, k_circle / 2.f, Panel::Style::Filled,
			[](const Object::Event& e) { press(e.tag_); }, static_cast<uint32_t>(i));
		Panel::make_icon(ctx, buttons[i].circle_, k_choices[i].icon_, k_icon, Panel::k_primary);
		buttons[i].label_ = Widgets::make_text(ctx, cell, caption, Panel::k_secondary);
		ctx.text(buttons[i].label_).set_text(k_choices[i].name_);
	}
	constexpr float k_side{k_circle + 2.f * (k_ring_gap + k_ring)};
	ring = ctx.create_ring(content,
		{.frame_ = {.y_ = Panel::k_padding - k_ring_gap - k_ring, .width_ = k_side, .height_ = k_side}, .thickness_ = k_ring});
	ctx.ring(ring).set_progress(1.f).set_color(Panel::k_primary);
	ctx.set_visible(ring, false);

	Screens::open(on_awake);
	Session::start(refresh);
	refresh();
}

void stop() {
	if(!content)
		return;
	Api::cancel_event(timer);
	timer = {};
	Session::stop();
	Screens::close();
	context->destroy(content);
	content = ring = {};
	buttons = {};
	selected.reset();
	armed.reset();
	is_busy = false;
}

void darken() {
	if(content && !is_busy)
		press(0);
}

}
