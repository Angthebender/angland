#include "config_store.hpp"

#include <algorithm>
#include <filesystem>

#include <QDesktopServices>
#include <QUrl>

#include "backend/plugins/manifest.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QUrl>

#include "backend/effects/glass.hpp"
#include "backend/wminfo/probe.hpp"
#include "config/config.hpp"

namespace {

constexpr int k_save_interval_ms{100};
// Editors replace a file in several steps; wait for the last one.
constexpr int k_reload_delay_ms{150};

/// @brief Returns alpha for a transparency in percent.
float to_alpha(int transparency) {
	return 1.f - static_cast<float>(std::clamp(transparency, 0, 100)) / 100.f;
}

/// @brief Parses #RRGGBB, giving it alpha; returns nullopt when tint is anything else.
std::optional<Color> to_color(const QString& tint, float alpha) {
	const auto parsed{Color::parse(tint.toStdString())};
	if(!parsed || tint.size() != 7)
		return std::nullopt;
	Color color{*parsed};
	color[3] = alpha;
	return color;
}

}

ConfigStore::ConfigStore(QObject* parent) : QObject{parent} {
	Config::init();
	config_                      = Config::get_config();
	workspace_support_           = static_cast<int>(WmInfo::probe_support());
	is_focused_window_supported_ = WmInfo::probe_focused_window();

	check_glass();

	save_timer_.setSingleShot(true);
	save_timer_.setInterval(k_save_interval_ms);
	connect(&save_timer_, &QTimer::timeout, this, [this] {
		if(has_unsaved_)
			save();
	});

	reload_timer_.setSingleShot(true);
	reload_timer_.setInterval(k_reload_delay_ms);
	connect(&reload_timer_, &QTimer::timeout, this, &ConfigStore::reload);
	const auto on_disk_change{[this] { reload_timer_.start(); }};
	connect(&watcher_, &QFileSystemWatcher::fileChanged, this, on_disk_change);
	connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, on_disk_change);

	reload();
}

ConfigStore::~ConfigStore() {
	if(has_unsaved_)
		save();
}

template<typename T, typename U>
void ConfigStore::update(T& field, U value) {
	const auto converted{static_cast<T>(value)};
	if(field == converted)
		return;
	field = converted;
	request_save();
	emit changed();
}

void ConfigStore::request_save() {
	has_unsaved_ = true;
	if(!save_timer_.isActive())
		save();
}

void ConfigStore::save() {
	has_unsaved_ = !Config::write(config_);
	set_file_state(has_unsaved_ ? FileState::Unsaved : FileState::Ok);
	// A failed write waits for the next change or retry(), not for the timer.
	if(!has_unsaved_)
		save_timer_.start();
}

void ConfigStore::watch() {
	const QString   path{get_path()};
	const QFileInfo info{path};
	// The folder shows a file that was deleted or replaced, which ends the watch on the file itself.
	for(const QString& target : {info.absolutePath(), path})
		if(QFileInfo::exists(target) && !watcher_.files().contains(target) && !watcher_.directories().contains(target))
			watcher_.addPath(target);
}

void ConfigStore::reload() {
	watch();
	if(has_unsaved_) {
		// A change made here wins over the file. If its write failed, the file may accept it now.
		if(file_state_ == FileState::Unsaved)
			save();
		return;
	}
	if(!Config::has_config()) {
		// Deleting a broken file is how to get a good one.
		if(file_state_ == FileState::Unreadable)
			save();
		return;
	}

	Config::AnglandConfig next{};
	if(!Config::read(next)) {
		set_file_state(FileState::Unreadable);
		return;
	}
	config_ = std::move(next);
	set_file_state(FileState::Ok);
	emit changed();
}

void ConfigStore::retry() {
	if(has_unsaved_)
		save();
	else
		reload();
}

void ConfigStore::set_file_state(FileState value) {
	if(file_state_ == value)
		return;
	file_state_ = value;
	emit file_state_changed();
}

QString ConfigStore::get_path() const {
	return QString::fromStdString(Config::get_path().string());
}

QString ConfigStore::get_short_path() const {
	const QString path{get_path()};
	const QString home{QDir::homePath() + QLatin1Char{'/'}};
	return path.startsWith(home) ? QStringLiteral("~/") + path.sliced(home.size()) : path;
}

bool ConfigStore::open_file() {
	return QDesktopServices::openUrl(QUrl::fromLocalFile(get_path()));
}

QString ConfigStore::get_tint() const {
	return QString::fromStdString(config_.color.to_string()).first(7).toUpper();
}

int ConfigStore::get_transparency() const {
	return static_cast<int>(std::lround((1.f - config_.color[3]) * 100.f));
}

void ConfigStore::set_color(const Color& value) {
	if(value.to_string() == config_.color.to_string())
		return;
	config_.color = value;
	request_save();
	emit changed();
}

void ConfigStore::set_tint(const QString& value) {
	if(const auto color{to_color(value, config_.color[3])})
		set_color(*color);
}

void ConfigStore::set_transparency(int value) {
	Color color{config_.color};
	color[3] = to_alpha(value);
	set_color(color);
}

void ConfigStore::set_look(const QString& tint, int transparency, bool blur, int liquid, int frost) {
	const auto color{to_color(tint, to_alpha(transparency))};
	if(!color)
		return;
	auto next{config_};
	next.color  = *color;
	next.blur   = blur;
	next.liquid = static_cast<uint8_t>(std::clamp(liquid, 0, int{Config::k_glass_max}));
	next.frost  = static_cast<uint8_t>(std::clamp(frost, 0, int{Config::k_glass_max}));
	if(next == config_)
		return;
	config_ = std::move(next);
	request_save();
	emit changed();
}

void ConfigStore::set_zone(int value) {
	update(config_.zone, std::clamp(value, int{Config::k_zone_auto}, int{std::numeric_limits<int16_t>::max()}));
}

void ConfigStore::set_anchor_top(int value) {
	update(config_.anchor_top, std::clamp(value, int{Config::k_anchor_top_min}, int{Config::k_anchor_top_max}));
}

void ConfigStore::set_all_monitors(bool value) {
	update(config_.all_monitors, value);
}

void ConfigStore::set_mirror_monitors(bool value) {
	update(config_.mirror_monitors, value);
}

void ConfigStore::set_notifications(bool value) {
	update(config_.notifications, value);
}

void ConfigStore::set_wallpaper_folder(const QString& value) {
	update(config_.wallpaper_folder, value.trimmed().toStdString());
}

void ConfigStore::set_fps(int value) {
	update(config_.fps, std::clamp(value, 0, int{std::numeric_limits<uint16_t>::max()}));
}

void ConfigStore::set_blur(bool value) {
	update(config_.blur, value);
}

void ConfigStore::set_liquid(int value) {
	update(config_.liquid, std::clamp(value, 0, int{Config::k_glass_max}));
}

void ConfigStore::set_frost(int value) {
	update(config_.frost, std::clamp(value, 0, int{Config::k_glass_max}));
}

QString ConfigStore::get_glass_line() const {
	return QStringLiteral("pcall(dofile, os.getenv(\"HOME\") .. \"/.config/angland/glass.lua\")");
}

void ConfigStore::check_glass() {
	const auto state{static_cast<GlassState>(Glass::probe())};
	if(state == glass_state_)
		return;
	glass_state_ = state;
	emit glass_state_changed();
}

void ConfigStore::copy(const QString& text) {
	QGuiApplication::clipboard()->setText(text);
}

void ConfigStore::set_twenty_four_h(bool value) {
	update(config_.twenty_four_h, value);
}

QVariantList ConfigStore::get_plugins() const {
	QVariantList out{};
	for(const Plugin::Manifest& m : Plugin::find_all(std::filesystem::path{ANGLAND_RESOURCE_DIR} / "plugins")) {
		const auto it{std::ranges::find(config_.plugins, m.id_, &Config::PluginPlace::id)};
		const auto place{it == config_.plugins.end() ? Config::PluginPlace{} : *it};
		out.append(QVariantMap{
			{"id", QString::fromStdString(m.id_)},
			{"name", QString::fromStdString(m.name_)},
			{"description", QString::fromStdString(m.description_)},
			{"glance", place.glance},
			{"pill", place.pill},
			{"tools", place.tools},
		});
	}
	return out;
}

void ConfigStore::set_plugin(const QString& id, const QString& place, bool is_on) {
	auto       next{config_.plugins};
	const auto name{id.toStdString()};
	auto       it{std::ranges::find(next, name, &Config::PluginPlace::id)};
	if(it == next.end())
		it = next.insert(next.end(), Config::PluginPlace{.id = name});
	(place == "glance" ? it->glance : place == "pill" ? it->pill : it->tools) = is_on;
	if(!it->glance && !it->pill && !it->tools)
		next.erase(it);
	update(config_.plugins, std::move(next));
}

void ConfigStore::open_plugin_folder() {
	const auto      folder{Plugin::get_user_folder()};
	std::error_code error{};
	std::filesystem::create_directories(folder, error);
	QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(folder.string())));
}

void ConfigStore::set_memory_in_bytes(bool value) {
	update(config_.memory_in_bytes, value);
}

QList<int> ConfigStore::get_custom_items() const {
	QList<int> out{};
	for(const auto item : config_.custom_items)
		out.append(static_cast<int>(item));
	return out;
}

void ConfigStore::set_custom_items(const QList<int>& value) {
	std::vector<Config::CustomItem> next{};
	for(const int item : value)
		if(item >= 0 && item < Config::k_custom_item_count)
			next.push_back(static_cast<Config::CustomItem>(item));
	update(config_.custom_items, std::move(next));
}

void ConfigStore::set_custom_interval(int value) {
	update(config_.custom_interval,
		std::clamp(value, int{Config::k_custom_interval_min}, int{Config::k_custom_interval_max}));
}

void ConfigStore::set_custom_workspaces(int value) {
	update(config_.custom_workspaces,
		std::clamp(value, int{Config::k_custom_workspaces_min}, int{Config::k_custom_workspaces_max}));
}

void ConfigStore::set_custom_gap(int value) {
	update(config_.custom_gap, std::clamp(value, int{Config::k_custom_gap_min}, int{Config::k_custom_gap_max}));
}

void ConfigStore::set_rests_on_glance(bool value) {
	update(config_.resting_page, value ? Config::k_resting_glance : Config::k_resting_time);
}

void ConfigStore::set_weather_fahrenheit(bool value) {
	update(config_.weather_fahrenheit, value);
}

void ConfigStore::set_weather_place(const QString& city, double latitude, double longitude) {
	// In one go: the island must not ask for a place that is half the old and half the new one.
	config_.weather_city      = city.toStdString();
	config_.weather_latitude  = latitude;
	config_.weather_longitude = longitude;
	request_save();
	emit changed();
}

void ConfigStore::set_device_alerts(bool value) {
	update(config_.device_alerts, value);
}

QVariantMap ConfigStore::get_device_icons() const {
	QVariantMap out{};
	for(const Config::DeviceIcon& choice : config_.device_icons)
		out.insert(QString::fromStdString(choice.device), QString::fromStdString(choice.icon));
	return out;
}

void ConfigStore::set_device_icon(const QString& device, const QString& icon) {
	auto choices{config_.device_icons};
	std::erase_if(choices, [key = device.toStdString()](const Config::DeviceIcon& c) { return c.device == key; });
	if(!icon.isEmpty())
		choices.push_back({.device = device.toStdString(), .icon = icon.toStdString()});
	update(config_.device_icons, std::move(choices));
}

QString ConfigStore::get_settings_appearance() const {
	const auto& value{config_.settings_appearance};
	const bool  is_known{value == Config::k_appearance_light || value == Config::k_appearance_dark};
	return QString::fromStdString(is_known ? value : std::string{Config::k_appearance_automatic});
}

void ConfigStore::set_settings_appearance(const QString& value) {
	update(config_.settings_appearance, value.toStdString());
}

void ConfigStore::set_shortcuts(std::vector<Config::Shortcut> value) {
	update(config_.shortcuts, std::move(value));
}
