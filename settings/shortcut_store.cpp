#include "shortcut_store.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <utility>

#include <unistd.h>

#include <QQmlEngine>

#include <xkbcommon/xkbcommon.h>

#include "backend/ipc.hpp"
#include "backend/wminfo/detect.hpp"
#include "config_store.hpp"

namespace {

// The island hears about a saved file at once; the second look is for a busy moment.
constexpr int  k_check_interval_ms{250};
constexpr int  k_checks{3};
constexpr auto k_timeout{std::chrono::milliseconds{200}};

QString to_qstring(std::string_view text) {
	return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

/// @brief Returns what is printed on a key: the character it types, or a short name.
QString to_cap(const std::string& key) {
	constexpr std::array k_names{
		std::pair{std::string_view{"space"}, "Space"},
		std::pair{std::string_view{"Return"}, "Return"},
		std::pair{std::string_view{"KP_Enter"}, "Enter"},
		std::pair{std::string_view{"Tab"}, "Tab"},
		std::pair{std::string_view{"Escape"}, "Esc"},
		std::pair{std::string_view{"BackSpace"}, "Backspace"},
		std::pair{std::string_view{"Delete"}, "Delete"},
		std::pair{std::string_view{"Prior"}, "Page Up"},
		std::pair{std::string_view{"Next"}, "Page Down"},
		std::pair{std::string_view{"Left"}, "←"},
		std::pair{std::string_view{"Right"}, "→"},
		std::pair{std::string_view{"Up"}, "↑"},
		std::pair{std::string_view{"Down"}, "↓"},
	};
	for(const auto& [name, cap] : k_names)
		if(name == key)
			return QString::fromUtf8(cap);
	if(const char32_t c{xkb_keysym_to_utf32(xkb_keysym_from_name(key.c_str(), XKB_KEYSYM_NO_FLAGS))};
		c > 0x20 && c != 0x7F && QChar::isPrint(c))
		return QString::fromUcs4(&c, 1).toUpper();
	return to_qstring(key.starts_with("XF86") ? std::string_view{key}.substr(4) : std::string_view{key}).replace('_', ' ');
}

QStringList to_caps(const Shortcuts::Chord& chord) {
	using Shortcuts::Modifier;
	QStringList caps{};
	for(const auto& [modifier, cap] : {std::pair{Modifier::Super, "Super"}, std::pair{Modifier::Ctrl, "Ctrl"},
			std::pair{Modifier::Alt, "Alt"}, std::pair{Modifier::Shift, "Shift"}})
		if(chord.mods & std::to_underlying(modifier))
			caps.append(QString::fromLatin1(cap));
	caps.append(to_cap(chord.key));
	return caps;
}

}

ShortcutStore::ShortcutStore(ConfigStore& config, QObject* parent) :
	QObject{parent},
	config_{config},
	keyboard_{[this] { emit capturing_changed(); }},
	seen_{config.get_shortcuts()},
	has_hyprland_{WmInfo::detect_compositor().compositor == WmInfo::Compositor::Hyprland &&
		!Ipc::Hyprland::get_socket_dir().empty()} {
	check_timer_.setSingleShot(true);
	check_timer_.setInterval(k_check_interval_ms);
	connect(&check_timer_, &QTimer::timeout, this, [this] {
		--checks_left_;
		read_system();
	});
	connect(&config_, &ConfigStore::changed, this, &ShortcutStore::on_config_change);
}

ShortcutStore* ShortcutStore::create(QQmlEngine* engine, QJSEngine*) {
	auto* const config{engine->singletonInstance<ConfigStore*>("AnglandSettings", "ConfigStore")};
	return config ? new ShortcutStore{*config} : nullptr;
}

void ShortcutStore::on_config_change() {
	if(seen_ == config_.get_shortcuts())
		return;
	seen_        = config_.get_shortcuts();
	checks_left_ = k_checks;
	check_timer_.start();
	emit changed();
}

void ShortcutStore::refresh() {
	checks_left_ = 0;
	read_system();
}

void ShortcutStore::read_system() {
	const int island{Ipc::Island::connect_running()};
	is_island_running_ = island != -1;
	if(island != -1)
		close(island);
	if(has_hyprland_)
		binds_ = Shortcuts::parse_binds(Ipc::Hyprland::request("j/binds", "Settings", k_timeout));
	const bool is_waiting{std::ranges::any_of(get_rows(),
		[](const QVariant& row) { return row.toMap()["state"].value<State>() == State::Waiting; })};
	if(checks_left_ > 0 && is_waiting)
		check_timer_.start();
	else
		checks_left_ = 0;
	emit changed();
}

QVariantMap ShortcutStore::make_row(Shortcuts::Action action) const {
	QVariantMap row{{"action", to_qstring(Shortcuts::get_command(action))}};
	const auto  finish{[&](State state) {
		row["state"] = QVariant::fromValue(state);
		return row;
	}};

	const auto& entries{config_.get_shortcuts()};
	const auto  entry{std::ranges::find(entries, Shortcuts::get_command(action), &Config::Shortcut::action)};
	if(entry == entries.end())
		return finish(State::None);
	const auto chord{Shortcuts::parse_chord(entry->keys)};
	if(!chord) {
		if(chord.error() == Shortcuts::ChordError::Empty)
			return finish(State::None);
		// Shown as it stands in the file, cut to what fits.
		row["caps"] = QStringList{to_qstring(entry->keys).left(18).simplified()};
		return finish(chord.error() == Shortcuts::ChordError::NeedsModifier ? State::NeedsModifier : State::Invalid);
	}
	row["caps"] = to_caps(*chord);

	for(auto it{entries.begin()}; it != entry; ++it)
		if(Shortcuts::find_action(it->action) && Shortcuts::parse_chord(it->keys) == *chord) {
			row["rival"]       = to_qstring(it->action);
			row["can_replace"] = true;
			return finish(State::Repeated);
		}
	if(!has_hyprland_ || !is_island_running_)
		return finish(State::Off);
	if(!binds_)
		return finish(State::Waiting);

	const auto usage{Shortcuts::find_usage(*binds_, *chord)};
	const bool is_settled{checks_left_ <= 0};
	if(usage.rival && (!entry->replace || is_settled)) {
		row["rival"]       = to_qstring(usage.rival->description).left(60).simplified();
		row["can_replace"] = !entry->replace && !usage.is_in_submap;
		return finish(State::Taken);
	}
	row["is_replacing"] = entry->replace;
	const bool is_bound{std::ranges::any_of(*binds_, [&](const Shortcuts::Bind& bind) {
		return bind.submap.empty() && Shortcuts::is_on(bind, *chord) && Shortcuts::get_action(bind) == action;
	})};
	return finish(is_bound ? State::Active : (is_settled ? State::Refused : State::Waiting));
}

QVariantList ShortcutStore::get_rows() const {
	QVariantList rows{};
	for(std::size_t i{}; i < Shortcuts::k_commands.size(); ++i)
		rows.append(make_row(static_cast<Shortcuts::Action>(i)));
	return rows;
}

bool ShortcutStore::is_default() const {
	return config_.get_shortcuts() == Config::get_suggested_shortcuts();
}

void ShortcutStore::set_keys(const QString& action, const QString& keys) {
	const std::string name{action.toStdString()};
	const auto        chord{Shortcuts::parse_chord(keys.toStdString())};
	if(!chord || !Shortcuts::find_action(name))
		return;
	auto entries{config_.get_shortcuts()};
	// The same keys again keep what was chosen about replacing.
	if(const auto it{std::ranges::find(entries, name, &Config::Shortcut::action)};
		it != entries.end() && Shortcuts::parse_chord(it->keys) == *chord)
		return;
	std::erase_if(entries, [&](const Config::Shortcut& e) { return e.action == name; });
	// Last, so this row is the one that says so when another has the keys.
	entries.push_back({.keys = Shortcuts::to_string(*chord), .action = name});
	config_.set_shortcuts(std::move(entries));
}

void ShortcutStore::clear(const QString& action) {
	auto entries{config_.get_shortcuts()};
	if(std::erase_if(entries, [name = action.toStdString()](const Config::Shortcut& e) { return e.action == name; }) > 0)
		config_.set_shortcuts(std::move(entries));
}

void ShortcutStore::replace(const QString& action) {
	auto       entries{config_.get_shortcuts()};
	const auto it{std::ranges::find(entries, action.toStdString(), &Config::Shortcut::action)};
	if(it == entries.end())
		return;
	const auto chord{Shortcuts::parse_chord(it->keys)};
	if(!chord)
		return;
	const auto is_other{[&](const Config::Shortcut& e) {
		return e.action != it->action && Shortcuts::parse_chord(e.keys) == *chord;
	}};
	if(std::ranges::any_of(entries, is_other)) {
		std::vector<Config::Shortcut> kept{};
		std::ranges::copy_if(entries, std::back_inserter(kept), std::not_fn(is_other));
		entries = std::move(kept);
	} else {
		it->replace = true;
	}
	config_.set_shortcuts(std::move(entries));
}

void ShortcutStore::restore_defaults() {
	config_.set_shortcuts(Config::get_suggested_shortcuts());
}

void ShortcutStore::capture(bool is_on) {
	is_on ? keyboard_.inhibit() : keyboard_.release();
}

QString ShortcutStore::get_key_name(quint32 scan_code, int qt_key) const {
	return keyboard_.get_name(scan_code, qt_key);
}
