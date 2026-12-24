#include "keyboard.hpp"

#include <array>
#include <cstring>
#include <utility>

#include <sys/mman.h>
#include <unistd.h>

#include <QGuiApplication>
#include <QtGui/qguiapplication_platform.h>

#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"

namespace {

QNativeInterface::QWaylandApplication* get_wayland() {
	return qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
}

QString to_name(xkb_keysym_t symbol) {
	std::array<char, 64> buffer{};
	const int            length{xkb_keysym_get_name(symbol, buffer.data(), buffer.size())};
	return symbol == XKB_KEY_NoSymbol || length <= 0 ? QString{} : QString::fromLatin1(buffer.data());
}

// For X11, where the keymap is not at hand.
xkb_keysym_t to_symbol(int qt_key) {
	constexpr std::array k_special{
		std::pair{Qt::Key_Tab, XKB_KEY_Tab},
		std::pair{Qt::Key_Backtab, XKB_KEY_Tab},
		std::pair{Qt::Key_Return, XKB_KEY_Return},
		std::pair{Qt::Key_Enter, XKB_KEY_KP_Enter},
		std::pair{Qt::Key_Escape, XKB_KEY_Escape},
		std::pair{Qt::Key_Backspace, XKB_KEY_BackSpace},
		std::pair{Qt::Key_Delete, XKB_KEY_Delete},
		std::pair{Qt::Key_Insert, XKB_KEY_Insert},
		std::pair{Qt::Key_Home, XKB_KEY_Home},
		std::pair{Qt::Key_End, XKB_KEY_End},
		std::pair{Qt::Key_PageUp, XKB_KEY_Prior},
		std::pair{Qt::Key_PageDown, XKB_KEY_Next},
		std::pair{Qt::Key_Left, XKB_KEY_Left},
		std::pair{Qt::Key_Right, XKB_KEY_Right},
		std::pair{Qt::Key_Up, XKB_KEY_Up},
		std::pair{Qt::Key_Down, XKB_KEY_Down},
	};
	for(const auto& [key, symbol] : k_special)
		if(key == qt_key)
			return static_cast<xkb_keysym_t>(symbol);
	if(qt_key >= Qt::Key_F1 && qt_key <= Qt::Key_F24)
		return static_cast<xkb_keysym_t>(XKB_KEY_F1 + (qt_key - Qt::Key_F1));
	return qt_key > 0 && qt_key < 0x100 ? xkb_utf32_to_keysym(static_cast<uint32_t>(qt_key)) : XKB_KEY_NoSymbol;
}

}

Keyboard::Keyboard(std::function<void()> on_change) : on_change_{std::move(on_change)} {
	const auto* const wayland{get_wayland()};
	if(!wayland || !wayland->display())
		return;

	static constexpr wl_registry_listener k_registry{
		.global = [](void* self, wl_registry* registry, uint32_t name, const char* interface, uint32_t) {
			auto& manager{static_cast<Keyboard*>(self)->manager_};
			if(!manager && std::strcmp(interface, zwp_keyboard_shortcuts_inhibit_manager_v1_interface.name) == 0)
				manager = static_cast<zwp_keyboard_shortcuts_inhibit_manager_v1*>(
					wl_registry_bind(registry, name, &zwp_keyboard_shortcuts_inhibit_manager_v1_interface, 1));
		},
		.global_remove = [](void*, wl_registry*, uint32_t) {},
	};
	// Qt reads the socket and dispatches our events with its own.
	registry_ = wl_display_get_registry(wayland->display());
	wl_registry_add_listener(registry_, &k_registry, this);
	listen();
}

Keyboard::~Keyboard() {
	release();
	if(manager_)
		zwp_keyboard_shortcuts_inhibit_manager_v1_destroy(manager_);
	if(keyboard_)
		wl_keyboard_destroy(keyboard_);
	if(registry_)
		wl_registry_destroy(registry_);
	xkb_keymap_unref(keymap_);
	xkb_context_unref(context_);
}

void Keyboard::listen() {
	const auto* const wayland{get_wayland()};
	// Asking a seat without a keyboard for one is a protocol error, which would end the program.
	if(keyboard_ || !wayland || !wayland->seat() || !wayland->keyboard())
		return;

	static constexpr wl_keyboard_listener k_keyboard{
		.keymap = [](void* data, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
			auto& self{*static_cast<Keyboard*>(data)};
			void* const text{format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1
				? mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED};
			close(fd);
			if(text == MAP_FAILED)
				return;
			if(!self.context_)
				self.context_ = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
			xkb_keymap* const next{self.context_ ? xkb_keymap_new_from_buffer(self.context_,
				static_cast<const char*>(text),
				strnlen(static_cast<const char*>(text), size),
				XKB_KEYMAP_FORMAT_TEXT_V1,
				XKB_KEYMAP_COMPILE_NO_FLAGS) : nullptr};
			munmap(text, size);
			if(next)
				xkb_keymap_unref(std::exchange(self.keymap_, next));
		},
		.enter = [](void* self, wl_keyboard*, uint32_t, wl_surface* surface, wl_array*) {
			static_cast<Keyboard*>(self)->focus_ = surface;
		},
		.leave = [](void* self, wl_keyboard*, uint32_t, wl_surface*) { static_cast<Keyboard*>(self)->focus_ = nullptr; },
		.key         = [](void*, wl_keyboard*, uint32_t, uint32_t, uint32_t, uint32_t) {},
		.modifiers   = [](void*, wl_keyboard*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {},
		.repeat_info = [](void*, wl_keyboard*, int32_t, int32_t) {},
	};
	keyboard_ = wl_seat_get_keyboard(wayland->seat());
	wl_keyboard_add_listener(keyboard_, &k_keyboard, this);
}

void Keyboard::inhibit() {
	listen(); // the keyboard may have been plugged in later
	const auto* const wayland{get_wayland()};
	if(inhibitor_ || !manager_ || !focus_ || !wayland)
		return;

	static constexpr zwp_keyboard_shortcuts_inhibitor_v1_listener k_inhibitor{
		.active = [](void* self, zwp_keyboard_shortcuts_inhibitor_v1*) { static_cast<Keyboard*>(self)->set_active(true); },
		.inactive = [](void* self, zwp_keyboard_shortcuts_inhibitor_v1*) { static_cast<Keyboard*>(self)->set_active(false); },
	};
	inhibitor_ = zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(manager_, focus_, wayland->seat());
	zwp_keyboard_shortcuts_inhibitor_v1_add_listener(inhibitor_, &k_inhibitor, this);
	wl_display_flush(wayland->display());
}

void Keyboard::release() {
	if(!inhibitor_)
		return;
	zwp_keyboard_shortcuts_inhibitor_v1_destroy(std::exchange(inhibitor_, nullptr));
	if(const auto* const wayland{get_wayland()})
		wl_display_flush(wayland->display());
	set_active(false);
}

void Keyboard::set_active(bool value) {
	if(std::exchange(is_active_, value) != value)
		on_change_();
}

QString Keyboard::get_name(quint32 scan_code, int qt_key) const {
	if(keymap_ && scan_code != 0) {
		// Hyprland compares with the first layout and without Shift: the key of "!" is called 1.
		const xkb_keysym_t* symbols{};
		if(xkb_keymap_key_get_syms_by_level(keymap_, scan_code, 0, 0, &symbols) == 1)
			return to_name(symbols[0]);
		return {};
	}
	return to_name(to_symbol(qt_key));
}
