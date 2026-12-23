#pragma once

#include <functional>

#include <QString>

struct wl_keyboard;
struct wl_registry;
struct wl_surface;
struct xkb_context;
struct xkb_keymap;
struct zwp_keyboard_shortcuts_inhibit_manager_v1;
struct zwp_keyboard_shortcuts_inhibitor_v1;

/// @brief What Qt does not offer about the keyboard: the plain name of a key, and keys the compositor has bound.
///
/// It listens on a wl_keyboard of its own. That also tells which surface has the focus, so no private Qt header is
/// needed and the program survives a Qt update. Outside Wayland it only knows Qt's keys.
class Keyboard {
public:
	/// @param on_change Runs when is_inhibiting() may have changed.
	explicit Keyboard(std::function<void()> on_change);
	~Keyboard();

	Keyboard(const Keyboard&)            = delete;
	Keyboard& operator=(const Keyboard&) = delete;

	/// @brief Asks the compositor to send every key to the focused window, until release() or until the window or
	/// the program is gone.
	void inhibit();
	void release();

	/// @brief Returns true while the compositor confirms it.
	bool is_inhibiting() const { return is_active_; }

	/// @brief Returns the XKB name of a key as if no modifier were held, like Hyprland compares it; empty if unknown.
	QString get_name(quint32 scan_code, int qt_key) const;

private:
	std::function<void()> on_change_{};

	wl_registry*                               registry_{};
	wl_keyboard*                               keyboard_{};
	wl_surface*                                focus_{};
	zwp_keyboard_shortcuts_inhibit_manager_v1* manager_{};
	zwp_keyboard_shortcuts_inhibitor_v1*       inhibitor_{};
	xkb_context*                               context_{};
	xkb_keymap*                                keymap_{};
	bool                                       is_active_{};

	void listen();
	void set_active(bool value);
};
