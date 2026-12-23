#include <array>
#include <cstdlib>
#include <memory>
#include <string_view>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <wayland-client.h>
#include <wayland-egl.h>

#include "gpu/egl_config.hpp"
#include "gpu/egl_vendor.hpp"
#include "gpu/gpu_surface.hpp"
#include "utils/log.hpp"

using namespace std;

namespace {

struct DeleteEglWindow {
	void operator()(wl_egl_window* window) const {
		if(window) {
			wl_egl_window_destroy(window);
		}
	}
};

EGLDisplay egl_display{EGL_NO_DISPLAY};
EGLConfig  egl_config{};
EGLContext egl_context{EGL_NO_CONTEXT};
EGLSurface current_surface{EGL_NO_SURFACE};
PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC swap_with_damage{};

void make_current(EGLSurface target) {
	if(target == current_surface && target != EGL_NO_SURFACE)
		return;
	if(!eglMakeCurrent(egl_display, target, target, egl_context))
		Log::fatal("eglMakeCurrent failed (0x{:x})", eglGetError());
	current_surface = target;
}

void init_device(wl_display* display) {
	// Name the platform explicitly: legacy eglGetDisplay makes libglvnd guess what
	// the native pointer is, which some vendors (NVIDIA) refuse.
	egl_display = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, nullptr);
	if(egl_display == EGL_NO_DISPLAY) {
		Log::logger(Log::LogLevel::Warning,
			"eglGetPlatformDisplay failed (0x{:x}), falling back to eglGetDisplay",
			eglGetError());
		egl_display = eglGetDisplay(reinterpret_cast<EGLNativeDisplayType>(display));
	}
	if(egl_display == EGL_NO_DISPLAY) {
		Log::fatal("eglGetDisplay failed (0x{:x})", eglGetError());
	}

	EGLint major{};
	EGLint minor{};
	if(!eglInitialize(egl_display, &major, &minor)) {
		Log::fatal("eglInitialize failed");
	}
	Log::logger(Log::LogLevel::Debug, "Using EGL {}.{}", major, minor);

	if(!eglBindAPI(EGL_OPENGL_ES_API)) {
		Log::fatal("eglBindAPI failed");
	}

	EGLint count{};
	if(!eglChooseConfig(egl_display, EglConfig::k_config_attributes.data(), &egl_config, 1, &count) || count == 0) {
		Log::fatal("eglChooseConfig failed");
	}

	egl_context = eglCreateContext(egl_display, egl_config, EGL_NO_CONTEXT, EglConfig::k_context_attributes.data());
	if(egl_context == EGL_NO_CONTEXT) {
		Log::fatal("eglCreateContext failed");
	}

	const char* const extensions{eglQueryString(egl_display, EGL_EXTENSIONS)};
	const string_view available{extensions ? extensions : ""};
	if(available.contains("EGL_KHR_swap_buffers_with_damage"))
		swap_with_damage = reinterpret_cast<PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC>(eglGetProcAddress("eglSwapBuffersWithDamageKHR"));
	else if(available.contains("EGL_EXT_swap_buffers_with_damage"))
		swap_with_damage = reinterpret_cast<PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC>(eglGetProcAddress("eglSwapBuffersWithDamageEXT"));
	Log::logger(Log::LogLevel::Debug, "EGL partial damage: {}", swap_with_damage ? "on" : "off");
}

void report_renderer() {
	const auto* renderer{reinterpret_cast<const char*>(glGetString(GL_RENDERER))};
	Log::logger(Log::LogLevel::Debug,
		"EGL vendor=\"{}\", GL renderer=\"{}\"",
		eglQueryString(egl_display, EGL_VENDOR),
		renderer ? renderer : "unknown");
	if(renderer &&
		(string_view(renderer).contains("llvmpipe") || string_view(renderer).contains("softpipe") ||
			string_view(renderer).contains("Software Rasterizer"))) {
		Log::logger(Log::LogLevel::Warning,
			"Using software rendering; check the GPU driver if CPU or RAM usage is high");
	}
}

}

namespace GpuSurface {

struct Window {
	unique_ptr<wl_egl_window, DeleteEglWindow> native_{};
	EGLSurface                                 surface_{EGL_NO_SURFACE};
	int                                        height_{};
};

Backend get_backend() {
	return Backend::Gles;
}

void select_driver() {
	EglVendor::select_for_wayland();
}

WindowPtr create_window(wl_display* display, wl_surface* surface, uint32_t buffer_width, uint32_t buffer_height) {
	const bool is_first{egl_context == EGL_NO_CONTEXT};
	if(is_first)
		init_device(display);

	WindowPtr window{new Window{}};
	window->height_ = static_cast<int>(buffer_height);
	window->native_.reset(
		wl_egl_window_create(surface, static_cast<int>(buffer_width), static_cast<int>(buffer_height)));
	if(!window->native_)
		Log::fatal("Failed to create wl_egl_window");

	window->surface_ = eglCreateWindowSurface(egl_display,
		egl_config,
		reinterpret_cast<EGLNativeWindowType>(window->native_.get()),
		nullptr);
	if(window->surface_ == EGL_NO_SURFACE)
		Log::fatal("eglCreateWindowSurface failed (0x{:x})", eglGetError());
	make_current(window->surface_);

	// Swap interval 0: the main loop paces frames itself (MainLoop::wait), so the
	// driver must not. With interval >= 1 NVIDIA's egl-wayland2 attaches
	// wp_fifo_v1 / wp_commit_timing_v1 to every commit; on Hyprland that lets the
	// layer size / viewport of a resize take effect a frame before the matching
	// buffer, so the island flashes at the wrong scale on every expand/collapse.
	// ANGLAND_SWAP_INTERVAL overrides it for testing.
	int swap_interval{0};
	if(const char* value{getenv("ANGLAND_SWAP_INTERVAL")}; value && *value != '\0') {
		swap_interval = atoi(value);
	}
	if(!eglSwapInterval(egl_display, swap_interval)) {
		Log::logger(Log::LogLevel::Warning, "eglSwapInterval({}) failed (0x{:x})", swap_interval, eglGetError());
	}

	if(is_first)
		report_renderer();
	return window;
}

void DestroyWindow::operator()(Window* window) const {
	if(!window)
		return;
	if(window->surface_ != EGL_NO_SURFACE) {
		// The context stays current without a surface, so textures can still be uploaded with no monitor attached.
		if(current_surface == window->surface_)
			make_current(EGL_NO_SURFACE);
		eglDestroySurface(egl_display, window->surface_);
	}
	delete window;
}

void resize(Window& window, uint32_t buffer_width, uint32_t buffer_height) {
	// Only tells the driver the size of the *next* buffer.
	window.height_ = static_cast<int>(buffer_height);
	wl_egl_window_resize(window.native_.get(), static_cast<int>(buffer_width), static_cast<int>(buffer_height), 0, 0);
}

sg_environment get_environment() {
	sg_environment result{};
	result.defaults.color_format = SG_PIXELFORMAT_RGBA8;
	result.defaults.depth_format = SG_PIXELFORMAT_NONE;
	result.defaults.sample_count = 1;
	return result;
}

sg_swapchain acquire(Window& window, uint32_t buffer_width, uint32_t buffer_height) {
	make_current(window.surface_);
	sg_swapchain result{};
	result.width          = static_cast<int>(buffer_width);
	result.height         = static_cast<int>(buffer_height);
	result.sample_count   = 1;
	result.color_format   = SG_PIXELFORMAT_RGBA8;
	result.depth_format   = SG_PIXELFORMAT_NONE;
	result.gl.framebuffer = 0;
	return result;
}

bool present(Window& window, const Damage& damage) {
	if(swap_with_damage) {
		// EGL counts rows from the bottom.
		array<EGLint, 4> rect{damage[0], window.height_ - damage[1] - damage[3], damage[2], damage[3]};
		if(!swap_with_damage(egl_display, window.surface_, rect.data(), 1))
			Log::fatal("eglSwapBuffersWithDamage failed (0x{:x})", eglGetError());
	} else if(!eglSwapBuffers(egl_display, window.surface_)) {
		Log::fatal("eglSwapBuffers failed (0x{:x})", eglGetError());
	}
	return true;
}

void finish() {
	glFinish();
	glReleaseShaderCompiler();
}

bool is_nvidia() {
	const auto* vendor{reinterpret_cast<const char*>(glGetString(GL_VENDOR))};
	return vendor && string_view(vendor) == "NVIDIA Corporation";
}

void shutdown() {
	if(egl_display != EGL_NO_DISPLAY) {
		eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);

		current_surface = EGL_NO_SURFACE;

		if(egl_context != EGL_NO_CONTEXT) {
			eglDestroyContext(egl_display, egl_context);
			egl_context = EGL_NO_CONTEXT;
		}

		eglTerminate(egl_display);
		egl_display = EGL_NO_DISPLAY;
		egl_config  = nullptr;
	}
}

}
