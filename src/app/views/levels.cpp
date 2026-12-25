#include "levels.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>
#include <utility>

#include "slider.hpp"
#include "app/API.hpp"
#include "app/island.hpp"
#include "backend/sysinfo/sysinfo.hpp"
#include "backend/timer.hpp"

using namespace std;
using namespace std::chrono;
using Levels::Id;

namespace {

constexpr float  k_min_brightness{.01f};
constexpr int    k_frames{30};
constexpr auto   k_settle_time{300ms};
constexpr size_t k_count{2};

enum class Glyph : uint8_t {
	L25,
	L50,
	L75,
	L100,
	Muted,
};

array<Slider, k_count>          sliders{};
array<optional<Glyph>, k_count> shown_glyphs{};
Timer::EventHandle              settle_timer{};

Slider& get(Id id) {
	return sliders[to_underlying(id)];
}

Glyph glyph_of(Id id, float level, bool is_muted) {
	if(id == Id::Sound && (is_muted || lround(level * 100.f) == 0))
		return Glyph::Muted;
	return static_cast<Glyph>(clamp(static_cast<int>(ceil(level * 4.f - 1e-3f)), 1, 4) - 1);
}

void show_glyph(Id id, Glyph glyph) {
	// The drawings sit below the middle of their 64px cells.
	constexpr float k_volume_center{35.5f / 64.f};
	constexpr float k_brightness_center{38.f / 64.f};
	if(auto& shown{shown_glyphs[to_underlying(id)]}; exchange(shown, glyph) == glyph)
		return;
	const int step{(to_underlying(glyph) + 1) * 25};
	if(glyph == Glyph::Muted)
		get(id).set_glyph("volume-icons/mute/volume-mute", k_frames, k_volume_center);
	else if(id == Id::Sound)
		get(id).set_glyph(format("volume-icons/static/volume-{}", step), 1, k_volume_center);
	else
		get(id).set_glyph(format("brightness-icons/static/brightness-{}", step), 1, k_brightness_center);
}

void on_settled() {
	settle_timer = {};
	Levels::sync(Id::Display, true);
	Levels::sync(Id::Sound, true);
	Island::request_redraw(true);
}

// The system answers a moment later, with values the user has already moved on from.
void restart_settle() {
	Api::cancel_event(settle_timer);
	settle_timer = Api::push_event(k_settle_time, on_settled, 0.f);
}

void on_volume(float level) {
	SysInfo::set_volume(level); // above zero it also unmutes
	if(level > 0.f)
		get(Id::Sound).set_dimmed(false);
	show_glyph(Id::Sound, glyph_of(Id::Sound, level, false));
	restart_settle();
}

void on_brightness(float level) {
	SysInfo::set_brightness(level);
	show_glyph(Id::Display, glyph_of(Id::Display, level, false));
	restart_settle();
}

}

namespace Levels {

void start(Object::Context& ctx, Object::Handle parent, Id id, float width) {
	const bool is_sound{id == Id::Sound};
	get(id).start(ctx,
		parent,
		{.width_      = width,
		 .height_     = k_height,
		 .min_        = is_sound ? 0.f : k_min_brightness,
		 .on_change_  = is_sound ? on_volume : on_brightness,
		 .on_release_ = restart_settle});
	sync(id, false);
}

void sync(Id id, bool should_animate) {
	Slider& s{get(id)};
	if(!s.is_started() || s.is_held() || Timer::is_pending(settle_timer))
		return;
	if(id == Id::Sound) {
		const auto v{SysInfo::get_volume()};
		s.set_enabled(v.has_value());
		s.set_level(v ? v->level_ : 0.f, should_animate);
		s.set_dimmed(v && v->is_muted_);
		show_glyph(id, glyph_of(id, v ? v->level_ : 0.f, v && v->is_muted_));
	} else if(const auto b{SysInfo::get_brightness()}) {
		s.set_level(*b, should_animate);
		show_glyph(id, glyph_of(id, *b, false));
	}
}

void stop() {
	Api::cancel_event(settle_timer);
	settle_timer = {};
	for(Slider& s : sliders)
		s.stop();
	shown_glyphs = {};
}

}
