#include "backend/sysinfo/spectrum.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <memory>
#include <numbers>

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include "backend/sysinfo/source.hpp"
#include "utils/log.hpp"
#include "utils/page_allocator.hpp"

using namespace std;

namespace {

using SysInfo::Spectrum::k_bands;

constexpr size_t k_fft_size{1024};
constexpr size_t k_hop{512};
constexpr float  k_rate{48000.f};

// Band edges in Hz, log spaced; band i covers [edge i, edge i + 1).
constexpr array<float, k_bands + 1> k_edges{40.f, 100.f, 200.f, 400.f, 800.f, 1600.f, 3100.f, 5800.f, 10500.f};
// Below this a band counts as silent: its bar rests and its average stays put.
constexpr float                     k_floor_db{-80.f};
// Each band is shown against its own recent average, so loudness, volume and the weak highs of
// music do not pin bars to either end: the average sits at k_rest and k_range_db spans the bar.
constexpr float                     k_start_db{-30.f};
constexpr float                     k_rest{0.4f};
constexpr float                     k_range_db{16.f};
constexpr float                     k_follow{0.004f};   // per analysis frame; about 2.5 s at 94 frames/s
// The first half second of sound follows fast, so a new stream settles before anyone notices.
constexpr float                     k_warmup_follow{0.15f};
constexpr unsigned                  k_warmup_frames{47};
// Per analysis frame, the share of the gap to the new value a bar closes: it rises briskly and
// settles slowly, about 30 ms and 130 ms at 94 frames/s.
constexpr float                     k_attack{0.3f};
constexpr float                     k_decay{0.08f};
constexpr float                     k_stale_decay{0.8f}; // per get_levels call without new audio
constexpr auto                      k_stale_after{chrono::milliseconds{120}};

// Loudness keeps the absolute level the bands throw away: the RMS of each hop, in dBFS.
constexpr float k_quiet_db{-48.f}; // reads 0
constexpr float k_loud_db{-8.f};   // reads 1
constexpr float k_hop_ms{1000.f * static_cast<float>(k_hop) / k_rate};
constexpr float k_loudness_rise_ms{80.f}; // time constants
constexpr float k_loudness_fall_ms{400.f};
constexpr float k_loudness_stale_decay{0.92f}; // per get_loudness call without new audio
constexpr float k_silence{0.005f};             // below this a reading is zero: nobody can see it

struct State : PageAllocated {
	pw_stream*                        stream_{};
	array<float, k_fft_size>          ring_{};
	size_t                            write_pos_{};
	size_t                            pending_{};
	array<float, k_fft_size>          window_{};
	array<complex<float>, k_fft_size> bins_{};
	array<float, k_bands>             levels_{};
	array<float, k_bands>             average_db_{};
	array<unsigned, k_bands>          heard_frames_{};
	float                             loudness_{};
	chrono::steady_clock::time_point  last_frame_{};
};

unique_ptr<State> state;

void (*sound_listener)(){};

[[nodiscard]] bool has_sound(const State& s) {
	return s.loudness_ > 0.f || ranges::any_of(s.levels_, [](float v) { return v > 0.f; });
}

[[nodiscard]] bool is_stale(const State& s) {
	return chrono::steady_clock::now() - s.last_frame_ > k_stale_after;
}

[[nodiscard]] float snap_silence(float v) {
	return v < k_silence ? 0.f : v;
}

void measure_loudness(State& s) {
	float power{};
	for(size_t i{}; i < k_hop; ++i) {
		const float v{s.ring_[(s.write_pos_ + k_fft_size - 1 - i) % k_fft_size]}; // newest hop
		power += v * v;
	}
	const float db{10.f * log10(power / static_cast<float>(k_hop) + 1e-18f)};
	const float target{clamp((db - k_quiet_db) / (k_loud_db - k_quiet_db), 0.f, 1.f)};
	static const float rise{1.f - exp(-k_hop_ms / k_loudness_rise_ms)};
	static const float fall{1.f - exp(-k_hop_ms / k_loudness_fall_ms)};
	s.loudness_ = snap_silence(s.loudness_ + (target - s.loudness_) * (target > s.loudness_ ? rise : fall));
}

void fft(array<complex<float>, k_fft_size>& a) {
	for(size_t i{1}, j{}; i < k_fft_size; ++i) {
		size_t bit{k_fft_size >> 1};
		for(; j & bit; bit >>= 1)
			j ^= bit;
		j ^= bit;
		if(i < j)
			swap(a[i], a[j]);
	}
	for(size_t len{2}; len <= k_fft_size; len <<= 1) {
		const float          angle{-2.f * numbers::pi_v<float> / static_cast<float>(len)};
		const complex<float> step{cos(angle), sin(angle)};
		for(size_t i{}; i < k_fft_size; i += len) {
			complex<float> w{1.f, 0.f};
			for(size_t k{}; k < len / 2; ++k) {
				const complex<float> u{a[i + k]};
				const complex<float> v{a[i + k + len / 2] * w};
				a[i + k]           = u + v;
				a[i + k + len / 2] = u - v;
				w                  *= step;
			}
		}
	}
}

void analyze(State& s) {
	const bool was_silent{!has_sound(s)};
	measure_loudness(s);

	auto& bins{s.bins_};
	for(size_t i{}; i < k_fft_size; ++i)
		bins[i] = s.ring_[(s.write_pos_ + i) % k_fft_size] * s.window_[i]; // oldest sample first
	fft(bins);

	const float bin_hz{k_rate / static_cast<float>(k_fft_size)};
	// The Hann window halves the amplitude and a real signal splits it between +f and -f.
	const float scale{4.f / static_cast<float>(k_fft_size)};
	for(size_t b{}; b < k_bands; ++b) {
		const size_t lo{max<size_t>(1, static_cast<size_t>(k_edges[b] / bin_hz))};
		const size_t hi{max(lo + 1, static_cast<size_t>(k_edges[b + 1] / bin_hz))};
		// The band's mean power, not its loudest bin: one bin flickers frame to frame.
		float        power{};
		size_t       count{};
		for(size_t i{lo}; i < hi && i < k_fft_size / 2; ++i, ++count)
			power += norm(bins[i]);
		const float db{10.f * log10(power / static_cast<float>(max<size_t>(count, 1)) * scale * scale + 1e-18f)};
		float&      average{s.average_db_[b]};
		float       v{};
		if(db > k_floor_db) {
			const bool is_warming_up{s.heard_frames_[b] < k_warmup_frames};
			s.heard_frames_[b] += is_warming_up ? 1 : 0;
			average += (db - average) * (is_warming_up ? k_warmup_follow : k_follow);
			v = clamp(k_rest + (db - average) / k_range_db, 0.f, 1.f);
		}
		float& level{s.levels_[b]};
		level = snap_silence(level + (v - level) * (v > level ? k_attack : k_decay));
	}
	s.last_frame_ = chrono::steady_clock::now();
	if(was_silent && sound_listener && has_sound(s))
		sound_listener();
}

// Runs on the loop that SysInfo::Pipewire::dispatch iterates, so no locking is needed.
void on_process(void* data) {
	State&     s{*static_cast<State*>(data)};
	pw_buffer* buffer{pw_stream_dequeue_buffer(s.stream_)};
	if(!buffer)
		return;
	const spa_data& d{buffer->buffer->datas[0]};
	if(d.data && d.chunk) {
		const auto*  bytes{static_cast<const uint8_t*>(d.data) + d.chunk->offset};
		const auto*  samples{reinterpret_cast<const float*>(bytes)};
		const size_t count{d.chunk->size / sizeof(float)};
		for(size_t i{}; i < count; ++i) {
			s.ring_[s.write_pos_] = samples[i];
			s.write_pos_          = (s.write_pos_ + 1) % k_fft_size;
			if(++s.pending_ >= k_hop) {
				s.pending_ = 0;
				analyze(s);
			}
		}
	}
	pw_stream_queue_buffer(s.stream_, buffer);
}

void on_state_changed(void*, pw_stream_state, pw_stream_state current, const char* error) {
	if(current == PW_STREAM_STATE_ERROR)
		Log::logger(Log::LogLevel::Warning, "SysInfo: spectrum stream error: {}", error ? error : "unknown");
}

const pw_stream_events k_events{[] {
	pw_stream_events e{};
	e.version       = PW_VERSION_STREAM_EVENTS;
	e.state_changed = on_state_changed;
	e.process       = on_process;
	return e;
}(),};

}

namespace SysInfo::Spectrum {

void start() {
	if(state)
		return;
	pw_loop* const loop{Pipewire::get_loop()};
	if(!loop)
		return;

	auto s{make_unique<State>()};
	s->average_db_.fill(k_start_db);
	for(size_t i{}; i < k_fft_size; ++i)
		s->window_[i] = 0.5f - 0.5f * cos(
			2.f * numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(k_fft_size)
			);

	// The shared context only has the protocol modules; new_simple builds a full one for this stream.
	// Two hops per wakeup are still more than the bars draw, and a shorter period would hold for the whole graph.
	s->stream_ = pw_stream_new_simple(loop,
		"angland-spectrum",
		pw_properties_new(PW_KEY_MEDIA_TYPE,
			"Audio",
			PW_KEY_MEDIA_CATEGORY,
			"Capture",
			PW_KEY_MEDIA_ROLE,
			"Music",
			PW_KEY_STREAM_CAPTURE_SINK,
			"true",
			PW_KEY_NODE_LATENCY,
			"1024/48000",
			nullptr),
		&k_events,
		s.get());

	if(!s->stream_) {
		Log::logger(Log::LogLevel::Warning, "SysInfo: cannot create spectrum stream");
		return;
	}

	array<uint8_t, 256> storage{};
	spa_pod_builder     builder{};
	spa_pod_builder_init(&builder, storage.data(), storage.size());
	spa_audio_info_raw info{};
	info.format      = SPA_AUDIO_FORMAT_F32;
	info.rate        = static_cast<uint32_t>(k_rate);
	info.channels    = 1;
	info.position[0] = SPA_AUDIO_CHANNEL_MONO;
	const spa_pod* params[1]{spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info)};

	const auto flags{static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS)};
	if(pw_stream_connect(s->stream_, PW_DIRECTION_INPUT, PW_ID_ANY, flags, params, 1) < 0) {
		Log::logger(Log::LogLevel::Warning, "SysInfo: cannot connect spectrum stream");
		pw_stream_destroy(s->stream_);
		return;
	}
	state = std::move(s);
}

void stop() {
	if(!state)
		return;
	pw_stream_destroy(state->stream_);
	state.reset();
}

bool is_active() {
	return state != nullptr;
}

array<float, k_bands> get_levels() {
	if(!state)
		return {};
	// A suspended sink delivers nothing, so fade out instead of freezing on the last frame.
	if(is_stale(*state))
		for(float& v : state->levels_)
			v = snap_silence(v * k_stale_decay);
	return state->levels_;
}

float get_loudness() {
	if(!state)
		return 0.f;
	if(is_stale(*state))
		state->loudness_ = snap_silence(state->loudness_ * k_loudness_stale_decay);
	return state->loudness_;
}

bool is_silent() {
	return !state || !has_sound(*state);
}

void set_sound_listener(void (*listener)()) {
	sound_listener = listener;
}

}
