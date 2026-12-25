#pragma once

#include <vector>

#include <QFileSystemWatcher>
#include <QList>
#include <QObject>
#include <QVariantList>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "config/config.hpp"

/// @brief Exposes the island's config file to QML and saves every change immediately.
///
/// Changes that come faster than k_save_interval_ms, such as a slider drag, are merged into one write per interval;
/// the last value is always written. Edits made to the file by other programs are picked up.
class ConfigStore : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON

	Q_PROPERTY(int zone READ get_zone WRITE set_zone NOTIFY changed)
	Q_PROPERTY(int zone_auto READ get_zone_auto CONSTANT)
	Q_PROPERTY(int anchor_top READ get_anchor_top WRITE set_anchor_top NOTIFY changed)
	Q_PROPERTY(int anchor_top_min READ get_anchor_top_min CONSTANT)
	Q_PROPERTY(int anchor_top_max READ get_anchor_top_max CONSTANT)
	Q_PROPERTY(bool all_monitors READ get_all_monitors WRITE set_all_monitors NOTIFY changed)
	Q_PROPERTY(bool mirror_monitors READ get_mirror_monitors WRITE set_mirror_monitors NOTIFY changed)
	Q_PROPERTY(bool notifications READ get_notifications WRITE set_notifications NOTIFY changed)
	Q_PROPERTY(QString wallpaper_folder READ get_wallpaper_folder WRITE set_wallpaper_folder NOTIFY changed)
	// The two halves of the config's `color`: #RRGGBB, and 100 % minus its alpha.
	Q_PROPERTY(QString tint READ get_tint WRITE set_tint NOTIFY changed)
	Q_PROPERTY(int transparency READ get_transparency WRITE set_transparency NOTIFY changed)
	Q_PROPERTY(int fps READ get_fps WRITE set_fps NOTIFY changed)
	Q_PROPERTY(bool blur READ get_blur WRITE set_blur NOTIFY changed)
	Q_PROPERTY(int liquid READ get_liquid WRITE set_liquid NOTIFY changed)
	Q_PROPERTY(int frost READ get_frost WRITE set_frost NOTIFY changed)
	Q_PROPERTY(GlassState glass_state READ get_glass_state NOTIFY glass_state_changed)
	// What the user adds to hyprland.lua so that Hyprland loads the glass.
	Q_PROPERTY(QString glass_line READ get_glass_line CONSTANT)
	Q_PROPERTY(bool twenty_four_h READ get_twenty_four_h WRITE set_twenty_four_h NOTIFY changed)
	// One map per plugin that is installed: id, name, description, glance, pill, tools.
	Q_PROPERTY(QVariantList plugins READ get_plugins NOTIFY changed)
	Q_PROPERTY(bool memory_in_bytes READ get_memory_in_bytes WRITE set_memory_in_bytes NOTIFY changed)
	Q_PROPERTY(QList<int> custom_items READ get_custom_items WRITE set_custom_items NOTIFY changed)
	Q_PROPERTY(int custom_interval READ get_custom_interval WRITE set_custom_interval NOTIFY changed)
	Q_PROPERTY(int custom_interval_min READ get_custom_interval_min CONSTANT)
	Q_PROPERTY(int custom_interval_max READ get_custom_interval_max CONSTANT)
	Q_PROPERTY(int custom_workspaces READ get_custom_workspaces WRITE set_custom_workspaces NOTIFY changed)
	Q_PROPERTY(int custom_workspaces_min READ get_custom_workspaces_min CONSTANT)
	Q_PROPERTY(int custom_workspaces_max READ get_custom_workspaces_max CONSTANT)
	Q_PROPERTY(int custom_gap READ get_custom_gap WRITE set_custom_gap NOTIFY changed)
	Q_PROPERTY(int custom_gap_min READ get_custom_gap_min CONSTANT)
	Q_PROPERTY(int custom_gap_max READ get_custom_gap_max CONSTANT)
	// True when the pill rests on Glance, false for the time.
	Q_PROPERTY(bool rests_on_glance READ get_rests_on_glance WRITE set_rests_on_glance NOTIFY changed)
	Q_PROPERTY(QString weather_city READ get_weather_city NOTIFY changed)
	Q_PROPERTY(bool weather_fahrenheit READ get_weather_fahrenheit WRITE set_weather_fahrenheit NOTIFY changed)
	Q_PROPERTY(bool device_alerts READ get_device_alerts WRITE set_device_alerts NOTIFY changed)
	// The icons the user chose, by the device's key.
	Q_PROPERTY(QVariantMap device_icons READ get_device_icons NOTIFY changed)
	// "automatic", "light" or "dark": the look of this window.
	Q_PROPERTY(QString settings_appearance READ get_settings_appearance WRITE set_settings_appearance NOTIFY changed)
	Q_PROPERTY(QString resource_dir READ get_resource_dir CONSTANT)
	// Path of the config file, with ~ for the home folder.
	Q_PROPERTY(QString short_path READ get_short_path CONSTANT)
	Q_PROPERTY(QString version READ get_version CONSTANT)
	// 0: no workspaces on this compositor, 1: workspaces without window counts, 2: with window counts.
	Q_PROPERTY(int workspace_support READ get_workspace_support CONSTANT)
	// True when the island can tell which window has focus on this compositor.
	Q_PROPERTY(bool focused_window_support READ get_focused_window_support CONSTANT)
	// Whether the file matches what the window shows; see FileState.
	Q_PROPERTY(FileState file_state READ get_file_state NOTIFY file_state_changed)

public:
	/// @brief How the last access to the config file went.
	enum class FileState : uint8_t {
		Ok,
		Unreadable, // The file exists but is not valid; defaults are shown and the file is left alone.
		Unsaved,    // The last change could not be written.
	};
	Q_ENUM(FileState)

	/// @brief Whether Hyprland can bend what is behind the island; see Glass::State.
	enum class GlassState {
		NoPlugin,
		NoLine,
		Ready,
	};
	Q_ENUM(GlassState)

	/// @brief Loads the config file, creating it with defaults if it is missing.
	explicit ConfigStore(QObject* parent = nullptr);

	/// @brief Writes a change that is still waiting for the next save.
	~ConfigStore() override;

	int        get_zone() const { return config_.zone; }
	int        get_zone_auto() const { return Config::k_zone_auto; }
	int        get_anchor_top() const { return config_.anchor_top; }
	int        get_anchor_top_min() const { return Config::k_anchor_top_min; }
	int        get_anchor_top_max() const { return Config::k_anchor_top_max; }
	bool       get_all_monitors() const { return config_.all_monitors; }
	bool       get_mirror_monitors() const { return config_.mirror_monitors; }
	bool       get_notifications() const { return config_.notifications; }
	QString    get_wallpaper_folder() const { return QString::fromStdString(config_.wallpaper_folder); }
	QString    get_tint() const;
	int        get_transparency() const;
	int        get_fps() const { return config_.fps; }
	bool       get_blur() const { return config_.blur; }
	int        get_liquid() const { return config_.liquid; }
	int        get_frost() const { return config_.frost; }
	GlassState get_glass_state() const { return glass_state_; }
	QString    get_glass_line() const;
	bool       get_twenty_four_h() const { return config_.twenty_four_h; }
	QVariantList get_plugins() const;
	/// @brief Shows a plugin in a place, "glance", "pill" or "tools", or takes it away there.
	Q_INVOKABLE void set_plugin(const QString& id, const QString& place, bool is_on);
	/// @brief Opens the folder where the user puts plugins, and creates it first.
	Q_INVOKABLE static void open_plugin_folder();
	bool       get_memory_in_bytes() const { return config_.memory_in_bytes; }
	QList<int> get_custom_items() const;
	int        get_custom_interval() const { return config_.custom_interval; }
	int        get_custom_interval_min() const { return Config::k_custom_interval_min; }
	int        get_custom_interval_max() const { return Config::k_custom_interval_max; }
	int        get_custom_workspaces() const { return config_.custom_workspaces; }
	int        get_custom_workspaces_min() const { return Config::k_custom_workspaces_min; }
	int        get_custom_workspaces_max() const { return Config::k_custom_workspaces_max; }
	int        get_custom_gap() const { return config_.custom_gap; }
	int        get_custom_gap_min() const { return Config::k_custom_gap_min; }
	int        get_custom_gap_max() const { return Config::k_custom_gap_max; }
	bool       get_rests_on_glance() const { return config_.resting_page == Config::k_resting_glance; }
	QString get_weather_city() const { return QString::fromStdString(config_.weather_city); }

	bool get_weather_fahrenheit() const { return config_.weather_fahrenheit; }

	void set_weather_fahrenheit(bool value);
	/// @brief Chooses where the weather is from; without a name there is none.
	Q_INVOKABLE void set_weather_place(const QString& city, double latitude, double longitude);

	bool        get_device_alerts() const { return config_.device_alerts; }
	void        set_device_alerts(bool value);
	QVariantMap get_device_icons() const;
	/// @brief Gives a device another icon; an empty one leaves the choice to the island again.
	Q_INVOKABLE void set_device_icon(const QString& device, const QString& icon);

	QString    get_settings_appearance() const;
	QString    get_resource_dir() const { return QStringLiteral(ANGLAND_RESOURCE_DIR); }
	QString    get_short_path() const;
	QString    get_version() const { return QStringLiteral(ANGLAND_VERSION); }
	int        get_workspace_support() const { return workspace_support_; }
	bool       get_focused_window_support() const { return is_focused_window_supported_; }
	FileState  get_file_state() const { return file_state_; }

	void set_zone(int value);
	void set_anchor_top(int value);
	void set_all_monitors(bool value);
	void set_mirror_monitors(bool value);
	void set_notifications(bool value);
	void set_wallpaper_folder(const QString& value);
	void set_tint(const QString& value);
	void set_transparency(int value);
	void set_fps(int value);
	void set_blur(bool value);
	void set_liquid(int value);
	void set_frost(int value);
	void set_twenty_four_h(bool value);
	void set_memory_in_bytes(bool value);
	void set_custom_items(const QList<int>& value);
	void set_custom_interval(int value);
	void set_custom_workspaces(int value);
	void set_custom_gap(int value);
	void set_rests_on_glance(bool value);
	void set_settings_appearance(const QString& value);

	/// @brief The keybinds as they stand in the file; ShortcutStore makes sense of them.
	const std::vector<Config::Shortcut>& get_shortcuts() const { return config_.shortcuts; }
	void                                 set_shortcuts(std::vector<Config::Shortcut> value);

	/// @brief Sets the parts of a style together, as one change.
	Q_INVOKABLE void set_look(const QString& tint, int transparency, bool blur, int liquid, int frost);

	/// @brief Asks Hyprland again whether it can show the glass.
	Q_INVOKABLE void check_glass();

	/// @brief Puts text on the clipboard.
	Q_INVOKABLE void copy(const QString& text);

	/// @brief After a failure, writes the unsaved change again or reads the file again.
	Q_INVOKABLE void retry();

	/// @brief Opens the config file in the user's editor; returns false if no app took it.
	Q_INVOKABLE bool open_file();

signals:
	void changed();
	void file_state_changed();
	void glass_state_changed();

private:
	Config::AnglandConfig config_{};
	int                   workspace_support_{};
	bool                  is_focused_window_supported_{};
	FileState             file_state_{FileState::Ok};
	GlassState            glass_state_{GlassState::NoPlugin};
	bool                  has_unsaved_{};
	QTimer                save_timer_{};
	QFileSystemWatcher    watcher_{};
	QTimer                reload_timer_{};

	template<typename T, typename U>
	void update(T& field, U value);

	void set_color(const Color& value);
	void set_file_state(FileState value);
	void request_save();
	void save();
	void watch();
	QString get_path() const;
	void reload();
};
