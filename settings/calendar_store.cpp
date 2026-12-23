#include "calendar_store.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <QMetaObject>
#include <QVariantMap>
#include <string_view>
#include <utility>

#include "backend/calendar/ics.hpp"

namespace {

constexpr int    k_read_delay_ms{60};
constexpr int    k_age_interval_ms{30'000};
constexpr size_t k_max_name{60};
constexpr size_t k_max_link{8 * 1024};

constexpr std::array k_colors{"#0A84FF", "#30D158", "#FF9F0A", "#BF5AF2", "#FF453A", "#64D2FF", "#FFD60A", "#AC8E68"};

QString describe(Accounts::LinkError error) {
	switch(error) {
		case Accounts::LinkError::Empty:
			return "Paste a link first.";
		case Accounts::LinkError::NotSecure:
			return "This link isn’t encrypted. It has to start with https:// or webcal://.";
		case Accounts::LinkError::NotLink:
			break;
	}
	return "This isn’t a link. It has to start with https:// or webcal://.";
}

/// @brief Says why a new link was turned down.
QString describe_new(Feed::Result result) {
	switch(result) {
		case Feed::Result::Offline:
			return "The server can’t be reached. Check your connection and try again.";
		case Feed::Result::NotFound:
			return "There is no calendar at this link. Copy it again, all of it.";
		case Feed::Result::Denied:
			return "This link needs a login. Copy the secret or public iCal link instead.";
		case Feed::Result::NotCalendar:
			return "This link opens a web page, not a calendar. Copy the one that is in iCal format.";
		case Feed::Result::TooLarge:
			return "This calendar is larger than 10 MB, which is more than Angland loads.";
		case Feed::Result::NotSecure:
			return "The connection to this server isn’t secure, so Angland doesn’t use it.";
		default:
			return "The server has a problem. Try again later.";
	}
}

/// @brief Says what is wrong with a connected calendar; empty for what goes away by itself.
QString describe_connected(Feed::Result result) {
	switch(result) {
		case Feed::Result::NotFound:
		case Feed::Result::Denied:
			return "The link doesn’t work any more. Remove this calendar and add it with a new link.";
		case Feed::Result::NotCalendar:
			return "The link doesn’t lead to a calendar any more. Remove it and add it with a new link.";
		case Feed::Result::TooLarge:
			return "This calendar has grown larger than 10 MB, which is more than Angland loads.";
		case Feed::Result::NotSecure:
			return "The connection to this server isn’t secure, so Angland doesn’t load it.";
		case Feed::Result::Failed:
			return "The server has a problem. Angland tries again every half hour.";
		default:
			return {};
	}
}

}

CalendarStore::CalendarStore(QObject* parent) :
	QObject{parent} {
	read_timer_.setSingleShot(true);
	read_timer_.setInterval(k_read_delay_ms);
	connect(&read_timer_, &QTimer::timeout, this, &CalendarStore::read);
	const auto on_disk_change{[this] { read_timer_.start(); }};
	connect(&watcher_, &QFileSystemWatcher::fileChanged, this, on_disk_change);
	connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, on_disk_change);
	age_timer_.setInterval(k_age_interval_ms);
	connect(&age_timer_, &QTimer::timeout, this, &CalendarStore::changed);
	read();
}

CalendarStore::~CalendarStore() {
	thread_.request_stop(); // the jthread waits for it, at most a second
}

void CalendarStore::read() {
	if(auto accounts{Accounts::load()}) {
		accounts_       = std::move(*accounts);
		has_file_error_ = false;
	} else {
		set_error(accounts.error());
	}
	status_ = Status::load();
	// Files are replaced, not written into, so each one has to be watched anew; without one, its folder tells.
	for(const std::filesystem::path& file : {Accounts::get_path(), std::filesystem::path{Status::get_path()}})
		if(!file.empty() && !watcher_.addPath(QString::fromStdString(file.string())))
			watcher_.addPath(QString::fromStdString(file.parent_path().string()));
	emit changed();
}

void CalendarStore::set_error(Accounts::FileError error) {
	has_file_error_ = true;
	file_error_     = error;
}

QString CalendarStore::get_file_problem() const {
	if(!has_file_error_)
		return {};
	const QString path{QString::fromStdString(Accounts::get_path().string())};
	switch(file_error_) {
		case Accounts::FileError::Link:
			return path +
				" is a symbolic link. Your calendar links are secret, so Angland keeps them only in a file of its own.";
		case Accounts::FileError::Unreadable:
			return path + " can’t be read.";
		case Accounts::FileError::Broken:
			return path + " has a mistake in it. Correct it, or delete it to start again.";
		case Accounts::FileError::Unwritable:
			break;
	}
	return path + " can’t be saved.";
}

QVariantList CalendarStore::get_rows() const {
	const auto   now{std::chrono::system_clock::now()};
	QVariantList rows{};
	for(const Accounts::Account& account : accounts_) {
		QString    status{};
		QString    problem{};
		const auto it{std::ranges::find(status_, account.id_, &Status::Entry::id_)};
		if(!account.is_enabled_) {
			status = "Off";
		} else if(it == status_.end()) {
			status = "Loads when Angland runs";
		} else {
			const QString updated{it->updated_
					? QString::fromStdString("Updated " + Status::format_age(now - *it->updated_))
					: QString{}};
			problem = describe_connected(it->result_);
			if(it->is_loading_ && !it->updated_)
				status = "Loading…";
			else if(it->result_ == Feed::Result::Offline)
				status = updated.isEmpty() ? QString{"Offline"} : "Offline. " + updated;
			else
				status = updated.isEmpty() ? QString{"Not loaded"} : updated;
		}
		rows.append(QVariantMap{
			{"id", QString::fromStdString(account.id_)},
			{"name", QString::fromStdString(account.name_)},
			{"color", QString::fromStdString(account.color_)},
			{"is_enabled", account.is_enabled_},
			{"status", status},
			{"problem", problem},
		});
	}
	return rows;
}

QStringList CalendarStore::get_colors() {
	QStringList colors{};
	for(const char* color : k_colors)
		colors.append(color);
	return colors;
}

void CalendarStore::set_live(bool is_live) {
	if(!is_live) {
		age_timer_.stop();
	} else if(!age_timer_.isActive()) {
		age_timer_.start();
		emit changed();
	}
}

template<typename T>
void CalendarStore::change(const QString& id, T&& apply) {
	// From the file as it is now: someone may have changed it a moment ago.
	auto accounts{Accounts::load()};
	if(!accounts) {
		set_error(accounts.error());
	} else {
		if(const auto it{std::ranges::find(*accounts, id.toStdString(), &Accounts::Account::id_)};
			it != accounts->end())
			apply(*accounts, it);
		if(const auto saved{Accounts::save(*accounts)}; !saved)
			set_error(saved.error());
		else
			accounts_ = std::move(*accounts);
	}
	emit changed();
}

void CalendarStore::set_enabled(const QString& id, bool is_enabled) {
	change(id, [&](auto&, auto it) { it->is_enabled_ = is_enabled; });
}

void CalendarStore::set_name(const QString& id, const QString& name) {
	if(const std::string clean{Ics::clean_line(name.toStdString(), k_max_name)}; !clean.empty())
		change(id, [&](auto&, auto it) { it->name_ = clean; });
}

void CalendarStore::set_color(const QString& id, const QString& color) {
	change(id, [&](auto&, auto it) { it->color_ = color.toStdString(); });
}

void CalendarStore::remove(const QString& id) {
	change(id, [](auto& accounts, auto it) { accounts.erase(it); });
}

void CalendarStore::fail(const QString& problem) {
	found_       = {};
	step_        = Step::Paste;
	add_problem_ = problem;
	emit found_changed();
}

void CalendarStore::check(const QString& text) {
	const std::string pasted{text.trimmed().toStdString()};
	const auto        link{Accounts::normalize_link(std::string_view{pasted}.substr(0, k_max_link))};
	if(!link)
		return fail(describe(link.error()));
	if(const auto it{std::ranges::find(accounts_, *link, &Accounts::Account::link_)}; it != accounts_.end())
		return fail(QString{"“%1” already has this link."}.arg(QString::fromStdString(it->name_)));

	found_ = {.id_ = Accounts::make_id(), .link_ = *link};
	// The first color nobody has yet.
	const auto free{std::ranges::find_if(k_colors,
		[&](std::string_view color) { return !std::ranges::contains(accounts_, color, &Accounts::Account::color_); })};
	found_.color_ = free == k_colors.end() ? k_colors[accounts_.size() % k_colors.size()] : *free;
	step_         = Step::Checking;
	add_problem_.clear();
	emit found_changed();

	// Joins the last check, which a new one can only follow after it has ended or was told to.
	thread_ = std::jthread{[this, id = ++check_, address = *link](const std::stop_token& stop) {
		auto calendar{Feed::load(address, stop)};
		if(stop.stop_requested())
			return;
		QMetaObject::invokeMethod(
			this,
			[this,
				id,
				error = calendar ? Feed::Result::Ok : calendar.error(),
				name  = calendar ? calendar->name_ : std::string{},
				count = calendar ? calendar->events_.size() : 0] {
				if(id != check_ || step_ != Step::Checking)
					return;
				if(error != Feed::Result::Ok)
					return fail(describe_new(error));
				found_.name_  = Ics::clean_line(name, k_max_name);
				found_events_ = static_cast<int>(count);
				step_         = Step::Found;
				emit found_changed();
			},
			Qt::QueuedConnection);
	}};
}

void CalendarStore::add(const QString& name) {
	if(step_ != Step::Found)
		return;
	const std::string clean{Ics::clean_line(name.toStdString(), k_max_name)};
	found_.name_ = clean.empty() ? "Calendar" : clean;
	auto accounts{Accounts::load()};
	if(!accounts) {
		set_error(accounts.error());
	} else if(accounts->size() < Accounts::k_max) {
		accounts->push_back(found_);
		if(const auto saved{Accounts::save(*accounts)}; !saved)
			set_error(saved.error());
		else
			accounts_ = std::move(*accounts);
	}
	emit changed();
	if(!has_file_error_)
		cancel();
}

void CalendarStore::cancel() {
	++check_;
	thread_.request_stop();
	fail({});
}
