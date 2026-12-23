#pragma once

namespace SysInfo::Chime {

/// @brief Plays a soft chime every 2 s until stop(). Does nothing if it plays already or PipeWire is unavailable.
void start();

/// @brief Fades the chime out and releases the stream.
void stop();

/// @brief Releases the stream at once.
void shutdown();

}
