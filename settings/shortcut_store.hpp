#pragma once

#include <optional>
#include <vector>

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include "backend/shortcuts/shortcut.hpp"
#include "keyboard.hpp"

class ConfigStore;
class QJSEngine;
class QQmlEngine;

/// @brief The keybinds page: which keys each action has, and whether they really work right now.
///
/// The truth comes from Hyprland's own list of binds, read when the page opens and after a change. It never polls.
class ShortcutStore : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON

	// One map per action: action, caps (names on the keys), state, rival (who has the keys), can_replace, is_replacing.
	Q_PROPERTY(QVariantList rows READ get_rows NOTIFY changed)
	Q_PROPERTY(bool is_default READ is_default NOTIFY changed)
	Q_PROPERTY(bool has_hyprland READ has_hyprland NOTIFY changed)
	Q_PROPERTY(bool is_island_running READ is_island_running NOTIFY changed)
	// True while the compositor sends every key here, also those it has bound.
	Q_PROPERTY(bool is_capturing READ is_capturing NOTIFY capturing_changed)

public:
	/// @brief How a row's keys are doing.
	enum class State : uint8_t {
		None,          // no keys
		Active,        // Hyprland has the bind
		Waiting,       // saved, not seen in Hyprland yet
		Off,           // nothing can bind them: no Hyprland, or no island
		Taken,         // someone else's bind has the keys
		Repeated,      // an earlier row has the keys
		NeedsModifier, // the config file was edited by hand
		Invalid,
		Refused, // Hyprland does not have the bind although it should
	};
	Q_ENUM(State)

	explicit ShortcutStore(ConfigStore& config, QObject* parent = nullptr);

	/// @brief Called by the QML engine.
	static ShortcutStore* create(QQmlEngine* engine, QJSEngine*);

	QVariantList get_rows() const;
	bool         is_default() const;
	bool         has_hyprland() const { return has_hyprland_; }
	bool         is_island_running() const { return is_island_running_; }
	bool         is_capturing() const { return keyboard_.is_inhibiting(); }

	/// @brief Asks Hyprland and the island again.
	Q_INVOKABLE void refresh();

	/// @brief Gives an action new keys, in the config's format. They never take someone else's bind by themselves.
	Q_INVOKABLE void set_keys(const QString& action, const QString& keys);
	Q_INVOKABLE void clear(const QString& action);

	/// @brief Takes the keys from whoever has them: another row loses them, or Hyprland's own bind goes.
	Q_INVOKABLE void replace(const QString& action);
	Q_INVOKABLE void restore_defaults();

	/// @brief Starts or ends receiving keys that the compositor has bound.
	Q_INVOKABLE void capture(bool is_on);

	/// @brief Returns the config's name of a pressed key, or an empty string.
	Q_INVOKABLE QString get_key_name(quint32 scan_code, int qt_key) const;

signals:
	void changed();
	void capturing_changed();

private:
	ConfigStore&                                config_;
	Keyboard                                    keyboard_;
	QTimer                                      check_timer_{};
	int                                         checks_left_{};
	std::vector<Config::Shortcut>               seen_{};
	std::optional<std::vector<Shortcuts::Bind>> binds_{};
	bool                                        has_hyprland_{};
	bool                                        is_island_running_{};

	void on_config_change();
	void read_system();
	QVariantMap make_row(Shortcuts::Action action) const;
};
