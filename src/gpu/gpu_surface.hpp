#pragma once

#include <array>
#include <cstdint>
#include <memory>

#include <sokol_gfx.h>

struct wl_display;
struct wl_surface;

// The graphics-API half of the Wayland backend. Each executable compiles in one
// implementation: EGL + GLES3 (angland) or Vulkan (angland-vulkan).

namespace GpuSurface {

enum class Backend : uint8_t {
	Gles,
	Vulkan,
};

/// @brief Returns the graphics API this executable was built with.
[[nodiscard]] Backend get_backend();

/// @brief Pins the graphics driver to one vendor where possible; call at startup before any threads exist.
void select_driver();

/// @brief One drawable per monitor; all of them share the device, its textures and its pipelines.
struct Window;

struct DestroyWindow {
	void operator()(Window* window) const;
};

using WindowPtr = std::unique_ptr<Window, DestroyWindow>;

/// @brief Creates a drawable for `surface`; the first call also creates the device.
[[nodiscard]] WindowPtr create_window(wl_display* display, wl_surface* surface, uint32_t buffer_width, uint32_t buffer_height);

/// @brief Announces the buffer size the window's next frames will be drawn at.
void resize(Window& window, uint32_t buffer_width, uint32_t buffer_height);

/// @brief Returns the environment to pass to sg_setup.
[[nodiscard]] sg_environment get_environment();

/// @brief Makes `window` current and acquires its render target; may be invalid (frame is skipped).
[[nodiscard]] sg_swapchain acquire(Window& window, uint32_t buffer_width, uint32_t buffer_height);

/// @brief Part of a frame that changed, in buffer pixels from the top left: x, y, width, height.
using Damage = std::array<int, 4>;

/// @brief Presents the frame drawn after acquire, telling the compositor only `damage` changed; returns false if nothing was committed, which only Vulkan
/// does (no acquired image, or an out-of-date swapchain).
bool present(Window& window, const Damage& damage);

/// @brief Blocks until queued GPU work completes and lets the driver drop its shader compiler state.
void finish();

/// @brief Returns true if rendering runs on the NVIDIA proprietary driver.
[[nodiscard]] bool is_nvidia();

/// @brief Destroys the device; call after sg_shutdown and once every window is gone.
void shutdown();

}
