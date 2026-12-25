#include "app/views/swipe_view.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <utility>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/views/clock_view.hpp"
#include "app/views/custom_view.hpp"
#include "app/views/music_parts.hpp"
#include "app/views/status_items.hpp"
#include "app/views/widgets.hpp"
#include "backend/sysinfo/spectrum.hpp"
#include "backend/timer.hpp"
#include "music/media.hpp"
#include "utils/log.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

constexpr float k_height{Widgets::k_page_height};
constexpr float k_radius{19.f};
constexpr float k_hidden_gap{4.f};

constexpr float k_vertical_tolerance{24.f};
constexpr float k_enter_threshold{0.56f};
constexpr float k_leave_threshold{0.44f};
constexpr float k_flick_reach{.15f};    // seconds a flick goes on after the release
constexpr auto  k_flick_rest{milliseconds{90}}; // held still for longer, it is no flick
constexpr float k_speed_memory{.04f};   // seconds the speed is averaged over
constexpr float k_shortest_move{.001f};

constexpr Timing k_settle{.duration_ = 220.f, .ease_ = Ease::OutCubic};
constexpr auto   k_tick{milliseconds{33}};
constexpr auto   k_notice{milliseconds{600}}; // before music that plays already takes the weather's place
constexpr auto   k_linger{seconds{8}};        // the pause between two songs is shorter
constexpr auto   k_fade_time{milliseconds{240}}; // what fades out is gone by then

struct Nodes {
	Handle content_{};
	Handle clock_{}, music_{}, custom_{};
};

struct Pose {
	float clock_x_{},     music_x_{},      custom_x_{};
	float clock_alpha_{}, music_alpha_{},  custom_alpha_{};
	float width_{};
};

Object::Context* context{};
SwipeView::Fonts fonts{};

void (*on_page)(StateType){};
void (*on_lift)(float dy, bool is_released){};

struct Drag {
	float start_progress_{};
	float last_x_{};
	float press_y_{};
	float speed_{}; // along the strip, pixels per second
	steady_clock::time_point moved_at_{};
};

struct Session {
	Handle    bg_{};
	Handle    room_{};
	Nodes     n_{};
	StateType page_{StateType::Clock};
	float     progress_{}; // -1 custom, 0 clock, 1 music

	optional<Drag>  drag_{};
	optional<float> lift_from_{}; // pointer y where an upward drag started

	Timer::EventHandle ticker_{};
	Timer::EventHandle cull_timer_{};
	Timer::EventHandle yield_timer_{};
	Timer::EventHandle linger_timer_{};
};

optional<Session> s{};

// Glance with the weather makes room for music and comes back after it, unless the user swiped meanwhile or Glance
// shows the music itself.
bool is_covered{};   // the music page is there instead of Glance
bool is_dismissed{}; // the user wants Glance, although music plays

bool has_clock_music{}; // the cover and the date stand beside the time

// The bars only move while they can be seen.
bool is_music_shown() {
	return s->drag_ || s->page_ == StateType::Music || (s->page_ == StateType::Custom && CustomView::has_music());
}

bool can_yield() {
	return s->page_ == StateType::Custom && CustomView::has_weather() && !CustomView::has_music();
}

bool is_playing() {
	const auto* state{Media::get_state()};
	return state && state->has_player_ && state->playback_ == LyricsMpris::Playback::Playing;
}

float progress_of(StateType t, source_location l = source_location::current()) {
	if(t == StateType::Clock)
		return 0.f;
	if(t == StateType::Music)
		return 1.f;
	if(t == StateType::Custom)
		return -1.f;

	Log::fatal("{}:{}: Wrong type: {}", l.file_name(), l.line(), std::to_underlying(t));
}

StateType page_of(float p, source_location l = source_location::current()) {
	if(p == 0.f)
		return StateType::Clock;
	if(p == 1.f)
		return StateType::Music;
	if(p == -1.f)
		return StateType::Custom;

	Log::fatal("{}:{}: Wrong value: {}", l.file_name(), l.line(), p);
}

float width_of(float p) {
	const float other{p >= 0.f ? MusicParts::k_pill_width : CustomView::get_width()};
	return ClockView::get_width() + (other - ClockView::get_width()) * abs(p);
}

float distance_of(float side) {
	return (ClockView::get_width() + (side >= 0.f ? MusicParts::k_pill_width : CustomView::get_width())) * .5f + k_hidden_gap;
}

Pose pose_of(float p) {
	const float clock_center{p * distance_of(p)};
	return {
		.clock_x_      = clock_center,
		.music_x_      = clock_center - distance_of(1.f),
		.custom_x_     = clock_center + distance_of(-1.f),
		.clock_alpha_  = 1.f - abs(p),
		.music_alpha_  = max(p, 0.f),
		.custom_alpha_ = max(-p, 0.f),
		.width_        = width_of(p),
	};
}

void place_pages(float p) {
	const Pose   pose{pose_of(p)};
	const Nodes& n{s->n_};
	context->set_prop(n.clock_, Prop::X, pose.clock_x_);
	context->set_prop(n.music_, Prop::X, pose.music_x_);
	context->set_prop(n.custom_, Prop::X, pose.custom_x_);
	context->set_opacity(n.clock_, pose.clock_alpha_);
	context->set_opacity(n.music_, pose.music_alpha_);
	context->set_opacity(n.custom_, pose.custom_alpha_);
}

// How much of the time's empty margin is in view; with music beside the time there is none.
float margin_share(float p) {
	return has_clock_music ? 0.f : 1.f - abs(p);
}

// What the signs add to a page; beside the time they fit into its margin.
float signs_width(float share) {
	return StatusItems::get_width() * (1.f - share);
}

void follow_pointer() {
	place_pages(s->progress_);
	const float share{margin_share(s->progress_)};
	StatusItems::set_clock_share(share);
	context->set_size(s->bg_, pose_of(s->progress_).width_ + signs_width(share), k_height);
}

void animate_pages(float p) {
	const Pose   pose{pose_of(p)};
	const Nodes& n{s->n_};
	const auto   to = [&](Handle h, Prop prop, float v) {
		context->animate(Object::TAnimDesc{.h_ = h, .to_ = v, .t_ = k_settle, .delay_ = 0.f, .p_ = prop});
	};
	StatusItems::set_clock_share(margin_share(p), &k_settle);
	to(n.clock_, Prop::X, pose.clock_x_);
	to(n.music_, Prop::X, pose.music_x_);
	to(n.custom_, Prop::X, pose.custom_x_);
	to(n.clock_, Prop::Opacity, pose.clock_alpha_);
	to(n.music_, Prop::Opacity, pose.music_alpha_);
	to(n.custom_, Prop::Opacity, pose.custom_alpha_);
}

// Returns true while they need another call to keep moving.
bool update_bars() {
	const bool is_active{is_playing()};
	const bool is_shared_moving{MusicParts::is_alive() && MusicParts::update_bars(is_active)};
	return CustomView::update_bars(is_active) || is_shared_moving;
}

// Only the pages that can be seen are alive, like the other views: a hidden page is stopped, not just made transparent.
void on_clock_resize() {
	if(!s)
		return;
	if(MusicParts::is_alive() && context->parent(MusicParts::get_root()) == s->n_.clock_)
		MusicParts::move(ClockView::get_cover_layout());
	if(s->drag_)
		follow_pointer();
	else if(s->page_ == StateType::Clock)
		on_page(s->page_);
}

void show_clock() {
	if(!ClockView::is_alive())
		ClockView::start(*context, s->n_.clock_, fonts.clock_, has_clock_music, on_clock_resize);
}

// The shared cover belongs to the page the pill rests on, from where the player can take it.
void bring_parts_to_clock() {
	MusicParts::start(*context, s->n_.clock_, 0.f, ClockView::get_cover_layout());
	ClockView::show_own_cover(false);
}

void on_custom_resize() {
	if(!s)
		return;
	if(s->drag_)
		follow_pointer();
	else if(s->page_ == StateType::Custom)
		on_page(s->page_);
}

void show_custom() {
	if(!CustomView::is_alive())
		CustomView::start(*context, s->n_.custom_, fonts.clock_, on_custom_resize);
	update_bars();
}

void show_music() {
	if(context->parent(MusicParts::get_root()) != s->n_.music_)
		MusicParts::start(*context, s->n_.music_, 0.f, MusicParts::k_pill);
	update_bars();
}

// Stops every page that is not the resting one, once a swipe has settled.
void drop_hidden() {
	if(s->drag_)
		return;
	if(s->page_ != StateType::Clock)
		ClockView::stop();
	if(s->page_ == StateType::Clock && has_clock_music) {
		if(context->parent(MusicParts::get_root()) != s->n_.clock_)
			bring_parts_to_clock();
	} else if(s->page_ != StateType::Music) {
		MusicParts::stop();
	}
	if(s->page_ != StateType::Custom)
		CustomView::stop();
}

void on_cull() {
	if(!s)
		return;
	s->cull_timer_ = {};
	drop_hidden();
}

void schedule_tick();

void on_tick() {
	if(!s)
		return;
	s->ticker_ = {};
	if(!is_music_shown() || !is_playing()) {
		MusicParts::listen(false);
		return;
	}
	const bool is_moving{update_bars()};
	Island::request_redraw(true);
	if(is_moving)
		schedule_tick(); // else on_sound() goes on
}

void schedule_tick() {
	const bool should_tick{is_music_shown() && is_playing()};
	MusicParts::listen(should_tick);
	if(!should_tick || Timer::is_pending(s->ticker_))
		return;
	s->ticker_ = Api::push_event(duration_cast<microseconds>(k_tick), on_tick, 0);
}

// Runs inside the capture stream's callback, so it only wakes the clock.
void on_sound() {
	if(s && !Timer::is_pending(s->ticker_))
		s->ticker_ = Api::push_event(duration_cast<microseconds>(k_tick), on_tick, 0);
}

void plan_cull(milliseconds after) {
	Api::cancel_event(s->cull_timer_);
	s->cull_timer_ = Api::push_event(duration_cast<microseconds>(after), on_cull, 0);
}

void set_clock_music(bool is_shown) {
	if(exchange(has_clock_music, is_shown) == is_shown || !ClockView::is_alive())
		return;
	const bool is_moving{s->drag_ || Timer::is_pending(s->cull_timer_)};
	ClockView::set_music(is_shown, !is_moving);
	if(s->drag_ || (is_moving && s->page_ != StateType::Clock)) {
		ClockView::show_own_cover(is_shown);
		if(s->drag_)
			follow_pointer();
		return;
	}
	if(is_shown) {
		// It may still be fading out from the last song.
		if(context->parent(MusicParts::get_root()) != s->n_.clock_) {
			bring_parts_to_clock();
			MusicParts::show(false, false);
		}
		MusicParts::move(ClockView::get_cover_layout());
		MusicParts::show(true, true);
	} else {
		if(MusicParts::is_alive())
			MusicParts::show(false, true);
		ClockView::show_own_cover(false);
		plan_cull(k_fade_time);
	}
	StatusItems::set_clock_share(margin_share(s->progress_), &k_settle);
	on_page(s->page_);
}

void on_linger() {
	if(!s)
		return;
	s->linger_timer_ = {};
	set_clock_music(is_playing());
}

// It comes at once and stays through the gap between two songs.
void follow_playback() {
	if(is_playing()) {
		Api::cancel_event(s->linger_timer_);
		s->linger_timer_ = {};
		set_clock_music(true);
	} else if(has_clock_music && !Timer::is_pending(s->linger_timer_)) {
		s->linger_timer_ = Api::push_event(k_linger, on_linger, 0);
	}
}

void go_to(StateType page);

void on_yield() {
	if(!s)
		return;
	s->yield_timer_ = {};
	if(s->drag_)
		return;
	if(is_playing()) {
		if(is_dismissed || !can_yield())
			return;
		go_to(StateType::Music);
		is_covered = true;
	} else {
		is_dismissed = false;
		if(exchange(is_covered, false) && s->page_ == StateType::Music)
			go_to(StateType::Custom);
	}
}

void plan_yield(milliseconds notice) {
	const bool is_music{is_playing()};
	if(!is_music && Timer::is_pending(s->yield_timer_))
		return;
	Api::cancel_event(s->yield_timer_);
	s->yield_timer_ = {};
	if(is_music ? !is_dismissed && can_yield() : is_covered || is_dismissed)
		s->yield_timer_ = Api::push_event(is_music ? notice : milliseconds{k_linger}, on_yield, 0);
}

void on_media(Media::Update u) {
	if(!s)
		return;
	if(Media::has_flag(u, Media::Update::State)) {
		plan_yield({});
		follow_playback();
	}
	const bool has_new_cover{Media::has_flag(u, Media::Update::Artwork)};
	CustomView::refresh_music(has_new_cover);
	if(has_new_cover)
		ClockView::refresh_own_cover();
	if(!MusicParts::is_alive() && !CustomView::has_music())
		return;
	if(MusicParts::is_alive() && has_new_cover)
		MusicParts::refresh_artwork();
	update_bars();
	schedule_tick();
	Island::request_redraw(true);
}

void begin_drag(const Object::Event& e) {
	const Nodes& n{s->n_};
	// A settle may still be running: continue from where the pages are, not where they head.
	s->progress_ = context->get_prop(n.music_, Prop::Opacity).value_or(0.f) -
		context->get_prop(n.custom_, Prop::Opacity).value_or(0.f);
	s->drag_ = Drag{
		.start_progress_ = s->progress_,
		.last_x_         = e.x_ - e.center_x_ - e.dx_,
		.press_y_        = e.y_ - e.dy_,
		.moved_at_       = steady_clock::now(),
	};

	// Both neighbours may come into view, and a settle may be about to stop the hidden ones.
	Api::cancel_event(s->cull_timer_);
	s->cull_timer_ = {};
	show_clock();
	ClockView::show_own_cover(has_clock_music); // the shared one goes to the music page
	show_music();
	show_custom();

	// Blocks the OSD and hover resizes until the swipe settles.
	Island::set_priority(Island::k_priority_expended);
	for(const Handle h : {n.clock_, n.music_, n.custom_}) {
		context->cancel_animation(h, Prop::X);
		context->cancel_animation(h, Prop::Opacity);
	}
	const Handle bg{s->bg_};
	context->cancel_animation(bg, Prop::W);
	context->cancel_animation(bg, Prop::H);
	context->set_size(bg, context->get_frame(bg).width_, k_height);
	context->rect(bg).set_radius(k_radius);

	schedule_tick();
	follow_pointer();
}

void update_drag(const Object::Event& e) {
	Drag&       d{*s->drag_};
	const float x{e.x_ - e.center_x_};
	const float dx{x - exchange(d.last_x_, x)};
	const auto  now{steady_clock::now()};
	const float seconds{max(duration<float>{now - exchange(d.moved_at_, now)}.count(), k_shortest_move)};
	d.speed_ += (dx / seconds - d.speed_) * min(seconds / k_speed_memory, 1.f);
	if(abs(e.y_ - d.press_y_) >= k_vertical_tolerance)
		return;
	// Work in pixels along the strip, so the side can change at the clock page.
	const float from{s->progress_ * distance_of(s->progress_)};
	const float to{from + dx};
	s->progress_ = clamp(to / distance_of(to), -1.f, 1.f);
	follow_pointer();
}

float resolve(float from, float to) {
	if(from >= .5f) {
		if(to <= -k_enter_threshold)
			return -1.f;
		return to <= k_leave_threshold ? 0.f : 1.f;
	}
	if(from <= -.5f) {
		if(to >= k_enter_threshold)
			return 1.f;
		return to >= -k_leave_threshold ? 0.f : -1.f;
	}
	if(to >= k_enter_threshold)
		return 1.f;
	return to <= -k_enter_threshold ? -1.f : 0.f;
}

void settle();

void go_to(StateType page) {
	if(page == StateType::Music)
		show_music();
	else
		show_custom();
	s->progress_ = progress_of(page);
	settle();
}

void end_drag() {
	const float start_progress{s->drag_->start_progress_};
	// A flick lands where it was heading, not where the pointer let go, but never two pages on.
	if(steady_clock::now() - s->drag_->moved_at_ < k_flick_rest) {
		const float now{s->progress_};
		const float reach{s->drag_->speed_ * k_flick_reach / distance_of(now)};
		s->progress_ = clamp(
			now + reach, start_progress >= .5f ? min(now, 0.f) : -1.f, start_progress <= -.5f ? max(now, 0.f) : 1.f);
	}
	s->drag_.reset();
	s->progress_ = resolve(start_progress, s->progress_);
	SwipeView::choose(page_of(s->progress_));
	settle();
}

void settle() {
	s->page_ = page_of(s->progress_);
	animate_pages(s->progress_);
	on_page(s->page_);
	schedule_tick();

	// Stop the pages that slid out once the settle animation is over.
	plan_cull(milliseconds{static_cast<long>(k_settle.duration_) + 40});
}

void on_drag(const Object::Event& e) {
	if(!s || e.button_ != Object::Button::Left)
		return;

	if(s->lift_from_) {
		const float dy{e.y_ - *s->lift_from_};
		const bool  is_released{e.type_ == Object::EventType::DragEnd};
		if(is_released)
			s->lift_from_.reset();
		on_lift(dy, is_released); // may stop this view
		return;
	}
	if(e.type_ == Object::EventType::DragStart && -e.dy_ > abs(e.dx_)) {
		s->lift_from_ = e.y_ - e.dy_;
		on_lift(e.dy_, false);
		return;
	}

	if(e.type_ == Object::EventType::DragStart) {
		begin_drag(e);
		update_drag(e);
	} else if(!s->drag_) {
		return;
	} else if(e.type_ == Object::EventType::Drag) {
		update_drag(e);
	} else {
		end_drag();
	}
}

void build() {
	const Handle       bg{s->bg_};
	Nodes&             n{s->n_};
	Object::LayoutData centered{};
	// Pinned to the top, so the page stays put while a panel collapses around it.
	centered.align_   = Object::Alignment::Start;
	context->set_layout(bg, centered);
	context->set_clip(bg, true);

	// The page takes what the status signs leave.
	s->room_ = context->create_group(bg, Frame{.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = k_height});
	context->set_size_mode(s->room_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	centered.justify_ = Object::Justify::Center;
	context->set_layout(s->room_, centered);
	StatusItems::start(bg, margin_share(s->progress_));

	// A zero-width anchor at the page's center. It has no layout, so page positions stick.
	n.content_ = context->create_group(s->room_, Frame{.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = k_height});
	n.clock_   = context->create_group(n.content_, Frame{.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = k_height});
	n.music_ = context->create_group(n.content_, Frame{.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = k_height});
	n.custom_ = context->create_group(n.content_, Frame{.x_ = 0.f, .y_ = 0.f, .width_ = 0.f, .height_ = k_height});
}

}

namespace SwipeView {

void init(Object::Context& ctx, const Fonts& arg_fonts, void (*arg_on_page)(StateType), void (*arg_on_lift)(float, bool)) {
	context = &ctx;
	fonts   = arg_fonts;
	on_page = arg_on_page;
	on_lift = arg_on_lift;
}

void start(Handle bg, StateType page) {
	stop();
	if(!bg)
		return;

	has_clock_music = is_playing();
	s.emplace(Session{.bg_ = bg, .page_ = page, .progress_ = progress_of(page)});
	build();

	if(page == StateType::Clock) {
		show_clock();
		if(has_clock_music)
			bring_parts_to_clock();
	} else if(page == StateType::Music)
		show_music();
	else if(page == StateType::Custom)
		show_custom();
	place_pages(s->progress_);
	schedule_tick();

	plan_yield(k_notice);

	context->on(bg, Object::EventType::DragStart | Object::EventType::Drag | Object::EventType::DragEnd, on_drag);
	Media::set_listener(on_media);
	SysInfo::Spectrum::set_sound_listener(on_sound);
}

void stop() {
	if(!s)
		return;
	Media::set_listener(nullptr);
	SysInfo::Spectrum::set_sound_listener(nullptr);
	Api::cancel_event(s->ticker_);
	Api::cancel_event(s->cull_timer_);
	Api::cancel_event(s->yield_timer_);
	Api::cancel_event(s->linger_timer_);
	ClockView::stop();
	MusicParts::stop();
	CustomView::stop();

	const Handle bg{s->bg_};
	context->off(bg, Object::EventType::DragStart | Object::EventType::Drag | Object::EventType::DragEnd);
	context->set_draggable(bg, false);
	context->destroy(s->room_);
	StatusItems::stop();
	context->clear_layout(bg);
	context->set_clip(bg, false);

	s.reset();
}

void choose(StateType page) {
	is_covered   = false;
	is_dismissed = page == StateType::Custom && is_playing();
}

bool is_weather_at(float x) {
	return s && s->page_ == StateType::Custom && CustomView::is_weather_at(x);
}

bool takes_parts(StateType page) {
	return page == StateType::Music || (page == StateType::Clock && is_playing());
}

uint32_t get_width(StateType state) {
	float width{ClockView::get_width()};
	if(state == StateType::Music)
		width = MusicParts::k_pill_width;
	else if(state == StateType::Custom)
		width = CustomView::get_width();
	return static_cast<uint32_t>(ceil(width + signs_width(margin_share(progress_of(state)))));
}

}
