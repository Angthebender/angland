#include "app/views/music_player.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "app/API.hpp"
#include "app/island.hpp"
#include "app/views/music_parts.hpp"
#include "app/views/panel.hpp"
#include "app/views/widgets.hpp"
#include "backend/sysinfo/spectrum.hpp"
#include "backend/timer.hpp"
#include "graphics/texture.hpp"
#include "music/media.hpp"
#include "music/spotify_bridge.hpp"
#include "utils/log.hpp"
#include "utils/page_allocator.hpp"

using namespace std;
using namespace std::chrono;
using Object::Handle;

namespace {

// DESIGN sections 4 and 5.
constexpr Color k_fill{1.f, 1.f, 1.f, .1f};
constexpr Color k_fill_hover{1.f, 1.f, 1.f, .16f};
constexpr Color k_faint{1.f, 1.f, 1.f, .4f};
constexpr float k_primary{1.f};
constexpr float k_secondary{.64f};
constexpr float k_disabled{.4f};

// Everything is placed by its visible ink: the artwork's top and the play glyph's bottom are both k_pad
// away from the island's edge, and so are the artwork's left and the last bar's right.
constexpr float k_pad{16.f};
constexpr float k_right{MusicPlayerView::k_width - k_pad};
constexpr float k_center_x{MusicPlayerView::k_width * .5f};
constexpr float k_art{56.f};
constexpr float k_art_radius{max(MusicPlayerView::k_radius - k_pad, 8.f)}; // concentric with the island
constexpr float k_digit_h{8.f};
constexpr float k_glyph_h{22.f};

constexpr float k_header_y{k_pad + k_art * .5f}; // row centers
constexpr float k_progress_y{k_pad + k_art + 14.f + k_digit_h * .5f};
constexpr float k_transport_y{k_progress_y + k_digit_h * .5f + 16.f + k_glyph_h * .5f};
static_assert(k_transport_y + k_glyph_h * .5f + k_pad == MusicPlayerView::k_height, "the height follows the content");

constexpr float k_text_x{k_pad + k_art + 12.f};
constexpr float k_bars_w{Widgets::bars_width(Widgets::k_bars_expanded)};
constexpr float k_text_w{k_right - k_bars_w - 16.f - k_text_x};
constexpr float k_line_step{20.f}; // title baseline to artist baseline

constexpr float k_bar_rest_h{4.f};
constexpr float k_bar_touch_h{8.f}; // hovered or scrubbing
constexpr float k_time_gap{10.f};
constexpr float k_scrub_h{28.f}; // click target
constexpr float k_scrub_below{10.f};
constexpr float k_scrub_beside{8.f};

constexpr float k_button_w{48.f};
constexpr float k_button_h{36.f};
constexpr float k_step{68.f};
constexpr float k_heart_w{20.f};
constexpr float k_pressed_size{.88f};
constexpr float k_hidden_size{.6f}; // where a glyph pops in from and shrinks to

constexpr float k_empty_tile{52.f};
constexpr float k_empty_tile_radius{16.f};
constexpr float k_empty_gap{14.f};
constexpr float k_note_size{28.f};

constexpr MusicParts::Layout k_parts{
	.art_        = {k_pad - k_center_x, k_pad, k_art, k_art},
	.art_radius_ = k_art_radius,
	.note_       = k_note_size,
	.bars_       = Widgets::k_bars_expanded,
	.bars_x_     = k_right - k_bars_w * .5f - k_center_x,
	.bars_y_     = k_header_y + Widgets::k_bars_expanded.get_nudge(),
};

constexpr auto k_tick{milliseconds{34}}; // just under 30 fps
constexpr auto k_reading_interval{1s}; // MPRIS announces jumps, but never that time goes by
constexpr auto k_length_delay{300ms};  // browsers send a new track first without its length

constexpr string_view k_unknown_time{"--:--"};

enum class Glyph : uint8_t {
	Play,
	Pause,
	Forward,
	Backward,
	Heart,
	HeartFilled,
	Note,
};

struct Icon {
	Handle h_{};
	float  width_{}; // natural size, for scaling
	float  height_{};
};

// A round highlight with one or two glyphs on top, of which one shows.
struct Button {
	Handle         root_{};
	Handle         halo_{};
	array<Icon, 2> icons_{};
	size_t         shown_{};
	bool           is_enabled_{true};
};

struct Nodes {
	Handle          player_{}, empty_{}; // one of the two shows
	Handle          lines_{}, title_{}, artist_{};
	Widgets::Digits elapsed_{}, total_{};
	Handle          scrub_{}, track_{}, fill_{};
	Button          previous_{}, play_{}, next_{}, heart_{};
};

Object::Context*       context{};
MusicPlayerView::Fonts fonts{};
Nodes                  n{};
Handle                 bg{};
Handle                 content{};
Handle                 rest{}; // everything but the parts shared with the pill
bool                   is_running{};
bool                   is_playing{};
bool                   is_idle{};
bool                   is_bars_moving{};
Timer::EventHandle     ticker{};

bool     is_scrubbing{};
bool     is_bar_hovered{};
float    scrub_fraction{};
uint64_t shown_track{};
steady_clock::time_point track_since{};
steady_clock::time_point next_reading{};

string shown_title{}, shown_artist{};
string shown_time_shape{}; // e.g. "00:00 0:00", what the time labels leave room for
float  track_w{};

// Optimistic play/pause: the UI flips on click and holds that until the player
// confirms (Spotify reports "Paused" ~265 ms after the command) or the timeout
// gives up and shows the real state again.
constexpr auto     k_predict_timeout{milliseconds{1500}};
optional<bool>     predicted_playing{};
milliseconds       predicted_position{}; // frozen progress while predicting a pause
Timer::EventHandle predict_timer{};

string shown_favorite{}; // Spotify track the heart shows

void fade(Handle h, float to, const Timing& t = Timings::k_quick) {
	context->animate(Object::TAnimDesc{.h_ = h, .to_ = to, .t_ = t, .delay_ = 0.f, .p_ = Prop::Opacity});
}

[[nodiscard]] string format_time(seconds t) {
	const auto total{max<long long>(0, t.count())};
	const auto h{total / 3600};
	const auto m{total / 60 % 60};
	const auto s{total % 60};
	return h > 0 ? format("{}:{:02}:{:02}", h, m, s) : format("{}:{:02}", m, s);
}

[[nodiscard]] float digit_center() {
	const Widgets::Ink ink{Widgets::get_ink(fonts.time_, "0")};
	return (ink.top_ + ink.bottom_) * .5f;
}

// Splits the row between the times and the bar. Room is kept for the longest time of the track, so the
// bar holds still while the digits count.
void fit_progress(string_view longest, string_view total) {
	string shape{format("{} {}", longest, total)};
	ranges::replace_if(shape, [](char c) { return c >= '0' && c <= '9'; }, '0');
	if(shape == shown_time_shape)
		return;
	shown_time_shape = shape;

	const float left{k_pad + Widgets::digits_width(n.elapsed_, longest) + k_time_gap};
	const float right{k_right - Widgets::digits_width(n.total_, total) - k_time_gap};
	track_w = right - left;
	context->set_pos(n.scrub_, left - k_scrub_beside, k_progress_y + k_scrub_below - k_scrub_h);
	context->set_size(n.scrub_, track_w + 2.f * k_scrub_beside, k_scrub_h);
	context->set_size(n.track_, track_w, context->get_frame(n.track_).height_);
}

[[nodiscard]] milliseconds get_length() {
	const auto* s{Media::get_state()};
	return s && s->has_player_ ? s->duration_.value_or(milliseconds{}) : milliseconds{};
}

[[nodiscard]] milliseconds get_position() {
	return predicted_playing == false ? predicted_position : Media::get_position();
}

[[nodiscard]] bool has_position() {
	const auto* s{Media::get_state()};
	return s && s->has_position_;
}

// Until then the bar keeps what it shows: it would jump to a track without an end and back.
[[nodiscard]] bool is_waiting_for_length() {
	return get_length() <= 0ms && steady_clock::now() - track_since < k_length_delay;
}

void update_progress() {
	if(is_waiting_for_length())
		return;
	const milliseconds length{get_length()};
	const bool         has_end{length > 0ms};
	const bool         is_known{has_position() || is_scrubbing};
	milliseconds       position{is_known ? get_position() : 0ms};
	if(is_scrubbing)
		position = milliseconds{llround(static_cast<double>(length.count()) * scrub_fraction)};
	if(has_end)
		position = min(position, length);
	const float fraction{has_end ? static_cast<float>(position.count()) / static_cast<float>(length.count()) : 0.f};

	const seconds passed{duration_cast<seconds>(position)};
	const seconds end{duration_cast<seconds>(length)};
	const string  total{has_end ? format_time(end) : string{k_unknown_time}};
	fit_progress(is_known ? format_time(max(passed, end)) : k_unknown_time, total);
	Widgets::set_digits(*context, n.elapsed_, is_known ? format_time(passed) : k_unknown_time);
	Widgets::set_digits(*context, n.total_, total);

	// Quarter pixels are finer than the eye and spare a layout for every smaller step.
	context->set_size(n.fill_, round(track_w * fraction * 4.f) * .25f, context->get_frame(n.fill_).height_);
}

[[nodiscard]] bool can_seek_now() {
	const auto* s{Media::get_state()};
	return s && s->has_player_ && get_length() > 0ms && !s->track_id_.empty() && s->capabilities_.can_control_ &&
		s->capabilities_.can_seek_;
}

// The bar thickens and the times brighten while the pointer can move them.
void update_touch() {
	const bool  is_touched{(is_bar_hovered || is_scrubbing) && can_seek_now()};
	const float h{is_touched ? k_bar_touch_h : k_bar_rest_h};
	if(context->get_anim_target(n.track_, Prop::H).value_or(context->get_frame(n.track_).height_) == h)
		return;
	Widgets::move_to(*context, n.track_, Prop::H, h, true);
	Widgets::move_to(*context, n.fill_, Prop::H, h, true);
	fade(n.elapsed_.group_, is_touched ? k_primary : k_secondary);
	fade(n.total_.group_, is_touched ? k_primary : k_secondary);
}

void on_tick();

// While the bars move this is their frame clock. In silence it only has to follow the time.
[[nodiscard]] milliseconds next_tick() {
	if(is_bars_moving)
		return k_tick;
	if(is_waiting_for_length())
		return k_length_delay;
	milliseconds wait{1000 - get_position().count() % 1000 + 2};
	if(const milliseconds length{get_length()}; length > 0ms && track_w > 0.f)
		wait = min(wait, milliseconds{static_cast<long>(static_cast<float>(length.count()) / (2.f * track_w))});
	return clamp(wait, k_tick, milliseconds{1002});
}

void schedule_tick() {
	const bool should_tick{is_running && (is_playing || is_waiting_for_length())};
	MusicParts::listen(is_running && is_playing);
	Api::cancel_event(ticker);
	ticker = should_tick ? Api::push_event(next_tick(), on_tick, 0) : Timer::EventHandle{};
}

void on_tick() {
	ticker = {};
	if(!is_running)
		return;
	if(is_playing) {
		is_bars_moving = MusicParts::update_bars(true);
		if(const auto now{steady_clock::now()}; now >= next_reading) {
			next_reading = now + k_reading_interval;
			Media::resync_position();
		}
	}
	update_progress();
	Island::request_redraw(true);
	schedule_tick();
}

// Runs inside the capture stream's callback, so it only wakes the clock.
void on_sound() {
	if(!is_running || !is_playing || is_bars_moving)
		return;
	is_bars_moving = true;
	Api::cancel_event(ticker);
	ticker = Api::push_event(k_tick, on_tick, 0);
}

void scale_icon(const Icon& icon, float scale, const Spring& s) {
	context->animate(Object::SAnimDesc{.h_ = icon.h_, .to_ = icon.width_ * scale, .s_ = s, .p_ = Prop::W});
	context->animate(Object::SAnimDesc{.h_ = icon.h_, .to_ = icon.height_ * scale, .s_ = s, .p_ = Prop::H});
}

void show_icon(Button& button, size_t shown, bool should_animate) {
	if(button.shown_ == shown)
		return;
	button.shown_ = shown;
	for(size_t i{}; i < button.icons_.size(); ++i) {
		const Icon& icon{button.icons_[i]};
		const float scale{i == shown ? 1.f : k_hidden_size};
		if(should_animate) {
			fade(icon.h_, i == shown ? 1.f : 0.f);
			scale_icon(icon, scale, i == shown ? Springs::k_bouncy : Springs::k_press);
			continue;
		}
		for(const Prop p : {Prop::Opacity, Prop::W, Prop::H})
			context->cancel_animation(icon.h_, p);
		context->set_opacity(icon.h_, i == shown ? 1.f : 0.f);
		context->set_size(icon.h_, icon.width_ * scale, icon.height_ * scale);
	}
}

void set_enabled(Button& button, bool is_enabled) {
	if(button.is_enabled_ == is_enabled)
		return;
	button.is_enabled_ = is_enabled;
	context->set_opacity(button.root_, is_enabled ? k_primary : k_disabled);
	if(!is_enabled)
		fade(button.halo_, 0.f);
}

[[nodiscard]] bool is_spotify_player() {
	const auto* s{Media::get_state()};
	return s && s->has_player_ && SpotifyBridge::is_spotify_service(s->service_);
}

[[nodiscard]] string get_spotify_uri() {
	const auto* s{Media::get_state()};
	return is_spotify_player() ? SpotifyBridge::track_uri_from_mpris(s->service_, s->track_id_, s->media_url_)
							   : string{};
}

void refresh_heart() {
	const bool is_visible{is_spotify_player()};
	context->set_visible(n.heart_.root_, is_visible);
	const string uri{get_spotify_uri()};
	const auto&  b{SpotifyBridge::get_state()};
	const bool   is_known{b.is_connected_ && b.is_known_ && !uri.empty() && b.track_uri_ == uri};
	set_enabled(n.heart_, is_known); // not dimmed while busy: that would flash on every click
	// Animate only what happens to the track on show, not the change to another one.
	show_icon(n.heart_, is_known && b.is_liked_ ? 1 : 0, is_known && uri == shown_favorite);
	shown_favorite = uri;
}

void on_bridge() {
	if(!is_running)
		return;
	refresh_heart();
	Island::request_redraw(true);
}

void toggle_favorite() {
	SpotifyBridge::set_favorite(get_spotify_uri(), !SpotifyBridge::get_state().is_liked_);
}

void show_line(Handle h, string& shown, const string& text, FontHandle font) {
	if(shown == text)
		return;
	const bool is_change{!shown.empty()};
	shown = text;
	context->text(h).set_text(Widgets::elide(text, font, k_text_w));
	if(!is_change)
		return;
	context->cancel_animation(h, Prop::Opacity);
	context->set_opacity(h, 0.f);
	fade(h, k_primary, Timings::k_content_in);
}

// Centers the lines on the artwork by their capitals; a title without an artist stands alone in the middle.
void place_lines() {
	const Widgets::Ink title{Widgets::get_ink(fonts.title_, "H")};
	const float        step{shown_artist.empty() ? 0.f : k_line_step};
	const float        baseline{round(k_header_y + (title.bottom_ - title.top_ - step) * .5f)};
	context->set_pos(n.title_, k_text_x, baseline - title.bottom_);
	context->set_pos(n.artist_, k_text_x, baseline + step - Widgets::get_ink(fonts.artist_, "H").bottom_);
}

void refresh();

void clear_prediction() {
	predicted_playing.reset();
	Api::cancel_event(predict_timer);
	predict_timer = {};
}

void on_predict_timeout() {
	predict_timer = {};
	if(!is_running || !predicted_playing)
		return;
	predicted_playing.reset(); // never confirmed: show what the player says
	refresh();
	Island::request_redraw(true);
}

void toggle_play() {
	const auto* s{Media::get_state()};
	if(!s || !s->has_player_)
		return;
	const bool  is_from{predicted_playing.value_or(s->playback_ == LyricsMpris::Playback::Playing)};
	const auto& caps{s->capabilities_};
	if(!caps.can_control_ || !(is_from ? caps.can_pause_ : caps.can_play_))
		return; // the player would refuse; don't fake a state change
	Media::play_pause();
	predicted_playing  = !is_from;
	predicted_position = Media::get_position();
	Api::cancel_event(predict_timer);
	predict_timer = Api::push_event(duration_cast<microseconds>(k_predict_timeout), on_predict_timeout, 0);
	refresh();
}

[[nodiscard]] bool has_nothing_to_show(const LyricsMpris::State* s) {
	return !s || !s->has_player_ ||
		(s->title_.empty() && s->artists_.empty() && s->playback_ != LyricsMpris::Playback::Playing);
}

void show_empty(bool should_show, bool should_animate) {
	if(is_idle == should_show)
		return;
	is_idle        = should_show;
	const auto set = [&](Handle h, float opacity) {
		if(should_animate)
			fade(h, opacity, Timings::k_content_in);
		else
			context->set_opacity(h, opacity);
	};
	set(n.empty_, is_idle ? 1.f : 0.f);
	set(n.player_, is_idle ? 0.f : 1.f);
	MusicParts::show(!is_idle, true);
}

void refresh_track(const LyricsMpris::State& s) {
	if(shown_track != s.track_revision_) {
		is_scrubbing = false; // the pointer was choosing a place in another track
		track_since  = steady_clock::now();
	}
	shown_track = s.track_revision_;

	string artists{};
	for(const string& a : s.artists_)
		artists += artists.empty() ? a : ", " + a;
	show_line(n.title_, shown_title, s.title_.empty() ? string{"Unknown Title"} : s.title_, fonts.title_);
	show_line(n.artist_, shown_artist, artists, fonts.artist_);
	place_lines();

	const LyricsMpris::Capabilities& caps{s.capabilities_};
	set_enabled(n.previous_, caps.can_control_ && caps.can_previous_);
	set_enabled(n.play_, caps.can_control_ && (caps.can_play_ || caps.can_pause_));
	set_enabled(n.next_, caps.can_control_ && caps.can_next_);
}

void refresh(bool should_animate) {
	const auto* s{Media::get_state()};
	const bool  is_actual{s && s->has_player_ && s->playback_ == LyricsMpris::Playback::Playing};
	const bool  is_now_idle{has_nothing_to_show(s)};
	if(predicted_playing && (*predicted_playing == is_actual || is_now_idle))
		clear_prediction(); // confirmed, or the player went away
	const bool is_now_playing{predicted_playing.value_or(is_actual)};

	show_empty(is_now_idle, should_animate);
	if(!is_now_idle) { // otherwise the last track fades out as it was
		refresh_track(*s);
		show_icon(n.play_, is_now_playing ? 1 : 0, should_animate);
		refresh_heart();
		update_progress();
		update_touch();
	}

	if(is_now_playing != is_playing) {
		is_playing     = is_now_playing;
		is_bars_moving = is_playing;
		if(!is_playing)
			MusicParts::update_bars(false);
	}
	schedule_tick();
}

void refresh() {
	refresh(true);
}

void refresh_artwork() {
	const bool has_art{Media::get_artwork() != nullptr};
	if(!has_art && is_idle)
		return; // the old cover fades out with the rest
	MusicParts::refresh_artwork();
}

void on_media(Media::Update u) {
	if(!is_running)
		return;
	bool is_shown{false}; // lyrics-only updates are not displayed here: no frame for them
	if(Media::has_flag(u, Media::Update::State)) {
		refresh();
		is_shown = true;
	}
	if(Media::has_flag(u, Media::Update::Artwork)) {
		refresh_artwork();
		is_shown = true;
	}
	if(is_shown)
		Island::request_redraw(true);
}

// Measured from the island's center: the surface may change size under a drag, the player does not.
[[nodiscard]] float pointer_to_fraction(const Object::Event& e) {
	const float x{e.x_ - e.center_x_ + k_center_x};
	const float left{context->get_frame(n.scrub_).x_ + k_scrub_beside};
	return clamp((x - left) / max(1.f, track_w), 0.f, 1.f);
}

void commit_scrub() {
	if(!is_scrubbing)
		return;
	is_scrubbing = false;
	if(can_seek_now()) {
		const int64_t      length{get_length().count()};
		const milliseconds target{min<int64_t>(llround(static_cast<double>(length) * scrub_fraction), length - 1)};
		if(predicted_playing == false)
			predicted_position = target;
		Media::set_position(target);
	}
}

void on_scrub(const Object::Event& e) {
	if(!is_running || e.target_ != n.scrub_)
		return;
	switch(e.type_) {
		case Object::EventType::HoverEnter:
			is_bar_hovered = true;
			break;
		case Object::EventType::HoverLeave:
			is_bar_hovered = false;
			commit_scrub(); // the pointer left the island with the button down
			break;
		case Object::EventType::Press:
			if(e.button_ != Object::Button::Left || !can_seek_now())
				return;
			is_scrubbing   = true;
			scrub_fraction = pointer_to_fraction(e);
			break;
		case Object::EventType::DragStart:
		case Object::EventType::Drag:
			if(!is_scrubbing)
				return;
			scrub_fraction = pointer_to_fraction(e);
			break;
		case Object::EventType::Release:
		case Object::EventType::DragEnd:
			commit_scrub();
			break;
		default:
			return;
	}
	update_progress();
	update_touch();
	Island::request_redraw(true);
}

[[nodiscard]] Button* button_of(Handle h) {
	for(Button* b : {&n.previous_, &n.play_, &n.next_, &n.heart_})
		if(b->root_ == h)
			return b;
	return nullptr;
}

void set_pressed(const Button& button, bool is_pressed) {
	context->animate(Object::TAnimDesc{
		.h_  = button.halo_,
		.to_ = (is_pressed ? k_fill_hover : k_fill)[3],
		.t_  = Timings::k_quick,
		.p_  = Prop::ColorA,
	});
	scale_icon(button.icons_[button.shown_],
		is_pressed ? k_pressed_size : 1.f,
		is_pressed ? Springs::k_press : Springs::k_bouncy);
}

void click(const Button& button) {
	if(&button == &n.previous_)
		Media::previous();
	else if(&button == &n.play_)
		toggle_play();
	else if(&button == &n.next_)
		Media::next();
	else
		toggle_favorite();
}

void on_button(const Object::Event& e) {
	const Button* const b{button_of(e.target_)};
	if(!is_running || !b || !b->is_enabled_)
		return;
	switch(e.type_) {
		case Object::EventType::HoverEnter:
			fade(b->halo_, 1.f);
			break;
		case Object::EventType::HoverLeave:
			fade(b->halo_, 0.f);
			set_pressed(*b, false); // the pointer may leave the island with the button down
			break;
		case Object::EventType::Press:
			if(e.button_ == Object::Button::Left)
				set_pressed(*b, true);
			break;
		case Object::EventType::Release:
			set_pressed(*b, false);
			break;
		case Object::EventType::Click:
			if(e.button_ == Object::Button::Left)
				click(*b);
			break;
		default:
			break;
	}
}

struct V2 {
	float x_{};
	float y_{};
};

[[nodiscard]] V2 operator-(V2 a, V2 b) {
	return {a.x_ - b.x_, a.y_ - b.y_};
}

[[nodiscard]] V2 operator+(V2 a, V2 b) {
	return {a.x_ + b.x_, a.y_ + b.y_};
}

[[nodiscard]] V2 operator*(V2 a, float k) {
	return {a.x_ * k, a.y_ * k};
}

[[nodiscard]] float dot(V2 a, V2 b) {
	return a.x_ * b.x_ + a.y_ * b.y_;
}

[[nodiscard]] float cross(V2 a, V2 b) {
	return a.x_ * b.y_ - a.y_ * b.x_;
}

[[nodiscard]] float len(V2 a) {
	return sqrt(dot(a, a));
}

// Exact signed distance to a triangle (negative inside).
[[nodiscard]] float sd_triangle(V2 p, V2 a, V2 b, V2 c) {
	const V2    e0{b - a}, e1{c - b}, e2{a - c};
	const V2    v0{p - a}, v1{p - b}, v2{p - c};
	const V2    q0{v0 - e0 * clamp(dot(v0, e0) / dot(e0, e0), 0.f, 1.f)};
	const V2    q1{v1 - e1 * clamp(dot(v1, e1) / dot(e1, e1), 0.f, 1.f)};
	const V2    q2{v2 - e2 * clamp(dot(v2, e2) / dot(e2, e2), 0.f, 1.f)};
	const float s{cross(e0, e2) > 0.f ? 1.f : -1.f};
	const float d{min({dot(q0, q0), dot(q1, q1), dot(q2, q2)})};
	const float w{min({s * cross(v0, e0), s * cross(v1, e1), s * cross(v2, e2)})};
	return -sqrt(d) * (w > 0.f ? 1.f : -1.f);
}

// Triangle pointing right, corners rounded by r, whose ink fills exactly `size` at `origin`.
// Rounding cuts the corners back, so the sharp triangle it starts from has to be larger.
struct RoundTriangle {
	V2    a_{}, b_{}, c_{};
	float r_{};

	RoundTriangle(V2 origin, V2 size, float r) :
		r_{r} {
		V2 outer{size};
		for(int i{}; i < 8; ++i) { // the cut depends on the angles: settles in a few rounds
			const float half_base{atan2(outer.x_, outer.y_ * .5f) * .5f};
			const float half_tip{atan2(outer.y_ * .5f, outer.x_)};
			outer = {size.x_ + r * (1.f / sin(half_tip) - 1.f), size.y_ + 2.f * r * (1.f / tan(half_base) - 1.f)};
		}
		// Rounding is an outward offset, so the triangle it is applied to lies r inside every edge.
		const float top{origin.y_ - (outer.y_ - size.y_) * .5f};
		const V2    a{origin.x_, top}, b{origin.x_, top + outer.y_}, c{origin.x_ + outer.x_, top + outer.y_ * .5f};
		const float la{len(c - b)}, lb{len(a - c)}, lc{len(b - a)};
		const float per{la + lb + lc};
		const V2    in{(a * la + b * lb + c * lc) * (1.f / per)};
		const float k{1.f - r * per / abs(cross(b - a, c - a))};
		a_ = in + (a - in) * k;
		b_ = in + (b - in) * k;
		c_ = in + (c - in) * k;
	}

	[[nodiscard]] float distance(V2 p) const { return sd_triangle(p, a_, b_, c_) - r_; }
};

[[nodiscard]] float sd_round_rect(V2 p, V2 origin, V2 size, float r) {
	const V2 half{size * 0.5f};
	const V2 d{p - (origin + half)};
	const V2 q{abs(d.x_) - half.x_ + r, abs(d.y_) - half.y_ + r};
	return len({max(q.x_, 0.f), max(q.y_, 0.f)}) + min(max(q.x_, q.y_), 0.f) - r;
}

// Coverage mask (R8) of `sdf` over a w x h logical box, at the output scale.
[[nodiscard]] Texture
rasterize(float scale, float sub_x, float sub_y, float w, float h, const function<float(V2)>& sdf) {
	scale = max(scale, 1.f);
	const int pw{static_cast<int>(ceil(w * scale + sub_x))};
	const int ph{static_cast<int>(ceil(h * scale + sub_y))};

	PageVector<uint8_t> px(static_cast<size_t>(pw) * static_cast<size_t>(ph));
	for(int y{0}; y < ph; ++y)
		for(int x{0}; x < pw; ++x) {
			const V2 p{(static_cast<float>(x) + 0.5f - sub_x) / scale, (static_cast<float>(y) + 0.5f - sub_y) / scale};
			const float d{sdf(p) * scale}; // in physical pixels
			const float coverage{clamp(0.5f - d, 0.f, 1.f)};
			px[static_cast<size_t>(y) * static_cast<size_t>(pw) + static_cast<size_t>(x)] =
				static_cast<uint8_t>(lround(coverage * 255.f));
		}

	Texture tex{};
	tex.upload(pw, ph, Texture::Format::R8, px);
	tex.set_scale(scale);
	return tex;
}

constexpr float k_aa{1.f};

// Heart in unit space: tip at the origin, lobes up to y ~= 1.1, |x| <= ~0.6 (Inigo Quilez).
[[nodiscard]] float sd_heart(V2 p) {
	p.x_ = abs(p.x_);
	if(p.y_ + p.x_ > 1.f)
		return len(p - V2{0.25f, 0.75f}) - numbers::sqrt2_v<float> / 4.f;
	const float t{0.5f * max(p.x_ + p.y_, 0.f)};
	const V2    a{p - V2{0.f, 1.f}};
	const V2    b{p - V2{t, t}};
	return sqrt(min(dot(a, a), dot(b, b))) * (p.x_ - p.y_ > 0.f ? 1.f : -1.f);
}

// Two beamed eighth notes, drawn for this project.
[[nodiscard]] float sd_note(V2 p) {
	constexpr float k_stem{1.9f};
	constexpr float k_left{9.4f};
	constexpr float k_right_x{23.f};
	constexpr float k_slope{-.17f};
	const auto      head = [&](V2 c) {
		constexpr float k_rx{4.1f};
		constexpr float k_ry{3.2f};
		const V2        d{p - c};
		const V2        q{(d.x_ * .94f - d.y_ * .34f) / k_rx, (d.x_ * .34f + d.y_ * .94f) / k_ry}; // tilted 20 degrees
		return (len(q) - 1.f) * k_ry;
	};
	const auto  beam_y = [](float x) { return 5.9f + k_slope * (x - k_left); };
	const float mid{(k_left + k_right_x + k_stem) * .5f};
	const float half{(k_right_x + k_stem - k_left) * .5f};
	const float beam{max(abs(p.y_ - beam_y(p.x_)) - 2.2f, abs(p.x_ - mid) - half)};
	return min({
		head({6.9f, 22.4f}),
		head({20.5f, 20.f}),
		sd_round_rect(p, {k_left, 5.f}, {k_stem, 17.f}, .5f),
		sd_round_rect(p, {k_right_x, 3.f}, {k_stem, 16.6f}, .5f),
		beam,
	});
}

[[nodiscard]] Texture make_glyph(Glyph g, float scale, float sub_x, float sub_y) {
	const auto draw = [&](float w, float h, const function<float(V2)>& sdf) {
		return rasterize(scale, sub_x, sub_y, w, h, sdf);
	};
	switch(g) {
		case Glyph::Play: {
			constexpr float     k_width{19.5f};
			constexpr float     k_nudge{3.f}; // half of this moves the glyph right: its weight sits left of its middle
			const RoundTriangle t{{k_aa + k_nudge, k_aa}, {k_width, k_glyph_h}, 2.4f};
			return draw(k_width + k_nudge + 2 * k_aa, k_glyph_h + 2 * k_aa, [=](V2 p) { return t.distance(p); });
		}
		case Glyph::Pause: {
			constexpr float k_bar{6.f};
			constexpr float k_gap{5.5f};
			constexpr float k_corner{1.8f};
			return draw(2 * k_bar + k_gap + 2 * k_aa, k_glyph_h + 2 * k_aa, [](V2 p) {
				return min(sd_round_rect(p, {k_aa, k_aa}, {k_bar, k_glyph_h}, k_corner),
					sd_round_rect(p, {k_aa + k_bar + k_gap, k_aa}, {k_bar, k_glyph_h}, k_corner));
			});
		}
		case Glyph::Forward:
		case Glyph::Backward: {
			constexpr float     k_height{15.f};
			constexpr float     k_width{13.5f};
			constexpr float     k_overlap{1.f};
			constexpr float     k_total{2 * k_width - k_overlap + 2 * k_aa};
			const RoundTriangle back{{k_aa, k_aa}, {k_width, k_height}, 1.7f};
			const RoundTriangle front{{k_aa + k_width - k_overlap, k_aa}, {k_width, k_height}, 1.7f};
			const bool          is_flipped{g == Glyph::Backward};
			return draw(k_total, k_height + 2 * k_aa, [=](V2 p) {
				if(is_flipped)
					p.x_ = k_total - p.x_;
				return min(back.distance(p), front.distance(p));
			});
		}
		case Glyph::Heart:
		case Glyph::HeartFilled: {
			// The outline is a stroke inside the filled silhouette, so both match.
			constexpr float k_corner{1.f};
			constexpr float k_stroke{1.75f};
			constexpr float k_factor{(k_heart_w - 2 * k_corner) / 1.2071f};
			constexpr float k_height{1.1036f * k_factor + 2 * k_corner};
			const bool      is_filled{g == Glyph::HeartFilled};
			return draw(k_heart_w + 2 * k_aa, k_height + 2 * k_aa, [=](V2 p) {
				const V2    unit{(p.x_ - k_aa - k_heart_w * .5f) / k_factor,
					(k_aa + k_height - k_corner - p.y_) / k_factor};
				const float d{sd_heart(unit) * k_factor - k_corner};
				return is_filled ? d : abs(d + k_stroke * .5f) - k_stroke * .5f;
			});
		}
		case Glyph::Note:
			return draw(k_note_size, k_note_size, sd_note);
	}
	return {};
}

[[nodiscard]] Icon make_icon(Handle parent, Glyph glyph) {
	const Handle h{context->create_text(parent, {})};
	// Redrawn by the scene when the output scale changes, so edges stay crisp.
	context->text(h)
		.set_color(Panel::k_primary)
		.set_raster(
			[](float scale, float sub_x, float sub_y, uintptr_t g) {
				return make_glyph(static_cast<Glyph>(g), scale, sub_x, sub_y);
			},
			static_cast<uintptr_t>(glyph));
	const Icon icon{h, context->text(h).get_texture_width(), context->text(h).get_texture_height()};
	context->set_size_mode(h, Object::Axis::Horizontal, Object::SizeMode::Fixed);
	context->set_size_mode(h, Object::Axis::Vertical, Object::SizeMode::Fixed);
	context->set_size(h, icon.width_, icon.height_);
	return icon;
}

[[nodiscard]] Button make_button(float center_x, Glyph first, optional<Glyph> second = {}) {
	Button b{};
	b.root_ = context->create_group(n.player_,
		{
			.x_      = center_x - k_button_w * .5f,
			.y_      = k_transport_y - k_button_h * .5f,
			.width_  = k_button_w,
			.height_ = k_button_h,
		});
	b.halo_ = context->create_rect(b.root_,
		Object::RectDesc{
			.frame_  = {(k_button_w - k_button_h) * .5f, 0.f, k_button_h, k_button_h},
			.color_  = k_fill,
			.radius_ = k_button_h * .5f,
		});
	context->set_opacity(b.halo_, 0.f);

	// Every glyph sits in its own centering box, so it keeps its middle while it changes size.
	const auto add = [&](Glyph g) {
		const Handle box{context->create_group(b.root_, {0.f, 0.f, k_button_w, k_button_h})};
		context->set_layout(box, Widgets::row(0.f));
		return make_icon(box, g);
	};
	b.icons_[0] = add(first);
	if(second) {
		b.icons_[1] = add(*second);
		b.shown_    = 1;
		show_icon(b, 0, false);
	}

	context->on(b.root_,
		Object::EventType::HoverEnter | Object::EventType::HoverLeave | Object::EventType::Press |
			Object::EventType::Release | Object::EventType::Click,
		on_button);
	return b;
}

void build_header() {
	n.lines_  = context->create_group(n.player_, {0.f, 0.f, 0.f, 0.f});
	n.title_  = Widgets::make_text(*context, n.lines_, fonts.title_, Panel::k_primary);
	n.artist_ = Widgets::make_text(*context, n.lines_, fonts.artist_, {1.f, 1.f, 1.f, k_secondary});
}

void build_progress() {
	const float y{k_progress_y - digit_center()};
	n.elapsed_ = Widgets::make_digits(*context, n.player_, fonts.time_, false);
	n.total_   = Widgets::make_digits(*context, n.player_, fonts.time_, true);
	context->set_pos(n.elapsed_.group_, k_pad, y);
	context->set_pos(n.total_.group_, k_right, y);
	context->set_opacity(n.elapsed_.group_, k_secondary);
	context->set_opacity(n.total_.group_, k_secondary);

	// The click target reaches further up than down: the buttons are below.
	n.scrub_ = context->create_group(n.player_, {0.f, 0.f, 0.f, k_scrub_h});
	const Handle       lane{context->create_group(n.scrub_,
		{
			.x_      = k_scrub_beside,
			.y_      = k_scrub_h - k_scrub_below - k_bar_touch_h * .5f,
			.width_  = 0.f,
			.height_ = k_bar_touch_h,
		})};
	Object::LayoutData centered{Widgets::row(0.f)};
	centered.justify_ = Object::Justify::Start;
	context->set_layout(lane, centered);
	n.track_ = context->create_rect(lane,
		{.frame_ = {0.f, 0.f, 0.f, k_bar_rest_h}, .color_ = k_fill_hover, .radius_ = k_bar_touch_h * .5f});
	context->set_clip(n.track_, true); // the fill starts inside the track's round end
	n.fill_ = context->create_rect(n.track_,
		{.frame_ = {0.f, 0.f, 0.f, k_bar_rest_h}, .color_ = Panel::k_primary, .radius_ = k_bar_touch_h * .5f});
	context->on(n.scrub_,
		Object::EventType::HoverEnter | Object::EventType::HoverLeave | Object::EventType::Press |
			Object::EventType::Release | Object::EventType::DragStart | Object::EventType::Drag |
			Object::EventType::DragEnd,
		on_scrub);
}

void build_empty() {
	const Widgets::Ink title{Widgets::get_ink(fonts.title_, "H")};
	const float        ink_h{k_empty_tile + k_empty_gap + title.bottom_ - title.top_ + k_line_step};
	const float        top{round((MusicPlayerView::k_height - ink_h) * .5f)};

	const Handle tile{context->create_rect(n.empty_,
		{
			.frame_  = {k_center_x - k_empty_tile * .5f, top, k_empty_tile, k_empty_tile},
			.color_  = k_fill,
			.radius_ = k_empty_tile_radius,
		})};
	context->set_layout(tile, Widgets::row(0.f));
	MusicPlayerView::make_note(*context, tile);

	const auto line = [&](string_view text, FontHandle font, float opacity, float baseline) {
		const Handle h{Widgets::make_text(*context, n.empty_, font, {1.f, 1.f, 1.f, opacity})};
		context->text(h).set_text(text);
		context->set_pos(h,
			round(k_center_x - context->text(h).get_texture_width() * .5f),
			baseline - Widgets::get_ink(font, "H").bottom_);
	};
	const float baseline{top + k_empty_tile + k_empty_gap + title.bottom_ - title.top_};
	line("Not Playing", fonts.title_, k_primary, baseline);
	line("Your music will show up here", fonts.artist_, k_secondary, baseline + k_line_step);
}

void build() {
	Object::LayoutData column{};
	column.dir_   = Object::Direction::Column;
	column.align_ = Object::Alignment::Center;
	context->set_layout(bg, column);
	context->set_clip(bg, true);

	constexpr Frame k_all{0.f, 0.f, MusicPlayerView::k_width, MusicPlayerView::k_height};
	content   = context->create_group(bg, k_all);
	rest      = context->create_group(content, k_all);
	n.empty_  = context->create_group(rest, k_all);
	n.player_ = context->create_group(rest, k_all);
	MusicParts::start(*context, content, k_center_x, k_parts);
	context->set_opacity(n.empty_, 0.f);

	build_empty();
	build_header();
	build_progress();
	n.previous_ = make_button(k_center_x - k_step, Glyph::Backward);
	n.play_     = make_button(k_center_x, Glyph::Play, Glyph::Pause);
	n.next_     = make_button(k_center_x + k_step, Glyph::Forward);
	n.heart_    = make_button(k_right - k_heart_w * .5f, Glyph::Heart, Glyph::HeartFilled);
}

}

namespace MusicPlayerView {

void start(Object::Context& arg_ctx, Handle arg_bg, const Fonts& arg_fonts) {
	if(!arg_bg) {
		Log::logger(Log::LogLevel::Error, "MusicPlayerView: invalid background");
		return;
	}

	stop();
	context = &arg_ctx;
	bg      = arg_bg;
	fonts   = arg_fonts;
	SpotifyBridge::reload(); // one stat; picks up a setup run after launch
	build();

	is_running = true;
	refresh(false);
	refresh_artwork();

	// The lines come in at the artwork's side while it travels here from the pill, not underneath it.
	if(const float lag{MusicParts::get_art_lag()}; lag > 0.f) {
		context->set_pos(n.lines_, lag, 0.f);
		context->animate(Object::SAnimDesc{
			.h_ = n.lines_, .to_ = 0.f, .s_ = Springs::k_expand, .delay_ = 0.f, .p_ = Prop::X});
	}

	Media::set_listener(on_media);
	SpotifyBridge::set_listener(on_bridge);
	SysInfo::Spectrum::set_sound_listener(on_sound);
	Media::resync_position(); // the local estimate may have drifted while hidden
}

Handle get_rest() {
	return rest;
}

Handle make_note(Object::Context& ctx, Handle parent) {
	context = &ctx;
	const Handle note{make_icon(parent, Glyph::Note).h_};
	ctx.text(note).set_color(k_faint);
	return note;
}

void stop() {
	if(!is_running)
		return;
	Media::set_listener(nullptr);
	SpotifyBridge::set_listener(nullptr);
	SysInfo::Spectrum::set_sound_listener(nullptr);
	clear_prediction();
	Api::cancel_event(ticker);
	MusicParts::stop();

	if(context->parent(content) == bg)
		context->destroy(content);
	context->clear_layout(bg);
	context->set_clip(bg, false);

	n              = {};
	content        = {};
	rest           = {};
	next_reading   = {};
	track_since    = {};
	bg             = {};
	ticker         = {};
	is_running     = false;
	is_playing     = false;
	is_idle        = false;
	is_bars_moving = false;
	is_scrubbing   = false;
	is_bar_hovered = false;
	shown_title.clear();
	shown_artist.clear();
	shown_time_shape.clear();
	shown_favorite.clear();
}

}
