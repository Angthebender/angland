#pragma once

#include <array>
#include <cstddef>

namespace SysInfo::Spectrum {

/// @brief Number of frequency bands returned by get_levels.
inline constexpr size_t k_bands{7};

/// @brief Starts capturing what the default output plays. Does nothing if already started or PipeWire is unavailable.
void start();

/// @brief Stops capturing and releases the stream. Levels read as zero afterward.
void stop();

/// @brief Returns true between a successful start and stop.
[[nodiscard]] bool is_active();

/// @brief Returns the smoothed level of each band, 0..1 from low to high frequencies.
/// All zero while stopped. Fades out by itself if the sink stops delivering audio.
[[nodiscard]] std::array<float, k_bands> get_levels();

/// @brief Returns how loud the output is, 0..1 for -48..-8 dBFS RMS, smoothed. Unlike the levels it is absolute,
/// so a quiet song reads low. Zero while stopped; fades out by itself if the sink stops delivering audio.
[[nodiscard]] float get_loudness();

/// @brief Returns true while every level and the loudness are zero, so whoever draws them can stop.
[[nodiscard]] bool is_silent();

/// @brief Registers the listener invoked when sound starts after silence; nullptr removes it.
/// It runs inside the capture stream's callback, so it must not call stop.
void set_sound_listener(void (*listener)());

}
