#include "backend/sysinfo/chime.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include "backend/sysinfo/source.hpp"
#include "backend/timer.hpp"
#include "utils/log.hpp"

using namespace std;
using namespace std::chrono_literals;

namespace {

constexpr uint32_t k_rate{48000};
constexpr uint32_t k_period{2 * k_rate};         // samples from one chime to the next
constexpr uint32_t k_fade{k_rate / 25};          // 40 ms, so stopping does not click
constexpr auto     k_release_after{250ms};       // the fade and what is still buffered

// The sound is made here, sample by sample, like a small glass bell: three rising notes that ring into each other.
struct Note {
	float start_{}; // seconds into the chime
	float pitch_{}; // Hz
	float gain_{};
};

struct Partial {
	float ratio_{}; // to the note's pitch
	float gain_{};
	float decay_{}; // seconds to 1/e
};

constexpr array k_notes{Note{0.f, 587.33f, .8f}, Note{.13f, 880.f, .9f}, Note{.26f, 1318.51f, .7f}};
constexpr array k_partials{Partial{1.f, 1.f, .34f}, Partial{2.01f, .22f, .18f}, Partial{4.2f, .07f, .06f}};
constexpr float k_attack{.006f};                 // seconds
constexpr float k_volume{.16f};
constexpr array k_swell{.5f, .75f, 1.f};         // the first chimes are the quietest

struct State {
	pw_stream* stream_{};
	uint32_t   position_{}; // in the current period
	size_t     round_{};
	uint32_t   fade_left_{k_fade};
	bool       is_ending_{};
};

unique_ptr<State>  state;
Timer::EventHandle release_timer{};

float make_sample(const float t) {
	float sum{};
	for(const Note& note : k_notes) {
		const float age{t - note.start_};
		if(age < 0.f)
			continue;
		const float attack{min(age / k_attack, 1.f)};
		for(const Partial& p : k_partials)
			sum += note.gain_ * p.gain_ * attack * exp(-age / p.decay_) *
				sin(2.f * numbers::pi_v<float> * fmod(note.pitch_ * p.ratio_ * age, 1.f));
	}
	return sum;
}

float take_sample(State& s) {
	const float swell{k_swell[min(s.round_, k_swell.size() - 1)]};
	float       v{make_sample(static_cast<float>(s.position_) / static_cast<float>(k_rate)) * k_volume * swell};
	// Nothing is left of the last note well before the end, but a period must still end at exactly zero.
	v *= min(1.f, static_cast<float>(k_period - s.position_) / static_cast<float>(k_fade));
	if(++s.position_ == k_period) {
		s.position_ = 0;
		++s.round_;
	}
	if(s.is_ending_) {
		v *= static_cast<float>(s.fade_left_) / static_cast<float>(k_fade);
		s.fade_left_ -= s.fade_left_ > 0 ? 1 : 0;
	}
	return v;
}

// Runs on the loop that SysInfo::Pipewire::dispatch iterates, so no locking is needed.
void on_process(void* data) {
	State&     s{*static_cast<State*>(data)};
	pw_buffer* buffer{pw_stream_dequeue_buffer(s.stream_)};
	if(!buffer)
		return;
	const spa_data& d{buffer->buffer->datas[0]};
	if(d.data && d.chunk) {
		auto*    out{static_cast<float*>(d.data)};
		uint32_t count{d.maxsize / static_cast<uint32_t>(sizeof(float))};
		if(buffer->requested > 0)
			count = min(count, static_cast<uint32_t>(buffer->requested));
		generate_n(out, count, [&s] { return take_sample(s); });
		d.chunk->offset = 0;
		d.chunk->stride = sizeof(float);
		d.chunk->size   = count * static_cast<uint32_t>(sizeof(float));
	}
	pw_stream_queue_buffer(s.stream_, buffer);
}

void on_state_changed(void*, pw_stream_state, pw_stream_state current, const char* error) {
	if(current == PW_STREAM_STATE_ERROR)
		Log::logger(Log::LogLevel::Warning, "SysInfo: chime stream error: {}", error ? error : "unknown");
}

const pw_stream_events k_events{[] {
	pw_stream_events e{};
	e.version       = PW_VERSION_STREAM_EVENTS;
	e.state_changed = on_state_changed;
	e.process       = on_process;
	return e;
}()};

void release() {
	release_timer = {};
	if(!state)
		return;
	pw_stream_destroy(state->stream_);
	state.reset();
}

}

namespace SysInfo::Chime {

void start() {
	if(state) {
		// Still fading from the one before: ring again from the beginning.
		if(state->is_ending_) {
			Timer::cancel(release_timer);
			release_timer = {};
			*state        = State{.stream_ = state->stream_};
		}
		return;
	}
	pw_loop* const loop{Pipewire::get_loop()};
	if(!loop)
		return;

	auto s{make_unique<State>()};
	// Long periods: a chime does not need to be quick, and the frame loop should not wake often for it.
	s->stream_ = pw_stream_new_simple(loop,
		"angland-chime",
		pw_properties_new(PW_KEY_MEDIA_TYPE,
			"Audio",
			PW_KEY_MEDIA_CATEGORY,
			"Playback",
			PW_KEY_MEDIA_ROLE,
			"Notification",
			PW_KEY_NODE_LATENCY,
			"4096/48000",
			nullptr),
		&k_events,
		s.get());
	if(!s->stream_) {
		Log::logger(Log::LogLevel::Warning, "SysInfo: cannot create chime stream");
		return;
	}

	array<uint8_t, 256> storage{};
	spa_pod_builder     builder{};
	spa_pod_builder_init(&builder, storage.data(), storage.size());
	spa_audio_info_raw info{};
	info.format      = SPA_AUDIO_FORMAT_F32;
	info.rate        = k_rate;
	info.channels    = 1;
	info.position[0] = SPA_AUDIO_CHANNEL_MONO;
	const spa_pod* params[1]{spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info)};

	const auto flags{static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS)};
	if(pw_stream_connect(s->stream_, PW_DIRECTION_OUTPUT, PW_ID_ANY, flags, params, 1) < 0) {
		Log::logger(Log::LogLevel::Warning, "SysInfo: cannot connect chime stream");
		pw_stream_destroy(s->stream_);
		return;
	}
	state = std::move(s);
}

void stop() {
	if(!state || state->is_ending_)
		return;
	state->is_ending_ = true;
	release_timer     = Timer::push(k_release_after, release, 0.f);
}

void shutdown() {
	Timer::cancel(release_timer);
	release();
}

}
