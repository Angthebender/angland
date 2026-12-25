#include "app/views/timer_ball.hpp"

#include <cmath>
#include <numbers>
#include <string>
#include <utility>

#include "app/clock_math.hpp"
#include "app/drop_motion.hpp"
#include "app/island.hpp"
#include "app/views/digits.hpp"
#include "app/views/palette.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"

using namespace std;
using Object::Handle;

namespace {

constexpr float k_ball{DropMotion::k_ball};
constexpr float k_inset{2.f};
constexpr float k_ring{k_ball - 2.f * k_inset};
constexpr float k_ring_line{2.f};
constexpr float k_hand{4.f};
constexpr float k_orbit{(k_ring - k_ring_line) * .5f};
constexpr float k_least_move{.5f / (2.f * numbers::pi_v<float> * k_orbit)}; // half a pixel along the ring
constexpr float k_paused_opacity{.55f};

Object::Context*           context{};
optional<TimerBall::Clock> now{};
string                     shown{};
Handle                     box{}, ring{}, hand{}, word{};
Digits                     digits{};

}

namespace TimerBall {

void init(Object::Context& ctx, const Handle parent, const FontHandle font) {
	context = &ctx;
	box     = ctx.create_group(parent, {.width_ = k_ball, .height_ = k_ball});
	ring    = ctx.create_ring(box,
		Object::RingDesc{
			.frame_     = {.x_ = k_inset, .y_ = k_inset, .width_ = k_ring, .height_ = k_ring},
			.color_     = Palette::k_orange,
			.track_     = Palette::k_orange_soft,
			.thickness_ = k_ring_line,
		});
	// The stopwatch has nothing to run out of: a hand goes round once a minute instead.
	hand = ctx.create_rect(
		box, Object::RectDesc{.frame_ = {.width_ = k_hand, .height_ = k_hand}, .color_ = Palette::k_orange, .radius_ = k_hand * .5f});
	const Handle row{ctx.create_group(box, {.width_ = k_ball, .height_ = k_ball})};
	ctx.set_layout(row, Widgets::row(0.f));
	digits.start(ctx, row, font, Digits::measure(font), Panel::k_primary);
	word = Widgets::make_text(ctx, row, font, Panel::k_primary);
}

bool set_clock(const optional<Clock>& clock) {
	const bool had_clock{now.has_value()};
	if(!clock) {
		now.reset();
		return had_clock;
	}
	const bool is_same_kind{now && now->is_stopwatch_ == clock->is_stopwatch_ && now->is_paused_ == clock->is_paused_};
	string     text{ClockMath::format_short(clock->time_, !clock->is_stopwatch_)};
	// The time stands still for whole minutes once it is long; then only the ring has to be drawn, when it has moved.
	if(is_same_kind && text == shown &&
		(clock->is_stopwatch_ ? clock->time_ == now->time_ : abs(clock->progress_ - context->ring(ring).get_progress()) < k_least_move))
		return false;
	now   = clock;
	shown = std::move(text);

	const bool is_word{shown.find(':') == string::npos};
	context->set_visible(digits.get_box(), !is_word);
	context->set_visible(word, is_word);
	if(is_word)
		context->text(word).set_text(shown);
	else
		digits.set_text(shown);
	context->ring(ring).set_progress(clock->is_stopwatch_ ? 0.f : clock->progress_);
	context->set_visible(hand, clock->is_stopwatch_);
	const float angle{static_cast<float>(clock->time_.count() % 60) / 60.f * 2.f * numbers::pi_v<float>};
	context->set_pos(hand, (k_ball - k_hand) * .5f + k_orbit * sin(angle), (k_ball - k_hand) * .5f - k_orbit * cos(angle));
	context->set_opacity(box, clock->is_paused_ ? k_paused_opacity : 1.f);
	Island::request_redraw(true);
	return !had_clock;
}

bool has_clock() {
	return now.has_value();
}

bool is_stopwatch() {
	return now && now->is_stopwatch_;
}

}
