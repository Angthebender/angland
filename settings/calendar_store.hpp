#pragma once

#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include "backend/calendar/accounts.hpp"
#include "backend/calendar/feed.hpp"
#include "backend/calendar/status.hpp"

/// @brief The calendars page: which calendars are connected and how they are doing.
///
/// A link goes in and never comes out again: no property has one. How a calendar is doing is read from the island's
/// status file; only a new link is loaded here, once, before it is saved.
class CalendarStore : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON

	// One map per calendar: id, name, color, is_enabled, status, problem.
	Q_PROPERTY(QVariantList rows READ get_rows NOTIFY changed)
	Q_PROPERTY(bool is_full READ is_full NOTIFY changed)
	// Why the file cannot be used; nothing may be changed then.
	Q_PROPERTY(QString file_problem READ get_file_problem NOTIFY changed)
	Q_PROPERTY(QStringList colors READ get_colors CONSTANT)

	// The calendar that is being added.
	Q_PROPERTY(Step step READ get_step NOTIFY found_changed)
	Q_PROPERTY(QString add_problem READ get_add_problem NOTIFY found_changed)
	Q_PROPERTY(QString found_name READ get_found_name NOTIFY found_changed)
	Q_PROPERTY(QString found_color READ get_found_color NOTIFY found_changed)
	Q_PROPERTY(int found_events READ get_found_events NOTIFY found_changed)

public:
	/// @brief How far adding a calendar has come.
	enum class Step : uint8_t {
		Paste,
		Checking,
		Found,
	};
	Q_ENUM(Step)

	explicit CalendarStore(QObject* parent = nullptr);
	~CalendarStore() override;

	QVariantList       get_rows() const;
	bool               is_full() const { return accounts_.size() >= Accounts::k_max; }
	QString            get_file_problem() const;
	static QStringList get_colors();
	Step               get_step() const { return step_; }
	QString            get_add_problem() const { return add_problem_; }
	QString            get_found_name() const { return QString::fromStdString(found_.name_); }
	QString            get_found_color() const { return QString::fromStdString(found_.color_); }
	int                get_found_events() const { return found_events_; }

	/// @brief Keeps the ages on the page right, only while someone looks at it.
	Q_INVOKABLE void set_live(bool is_live);

	Q_INVOKABLE void set_enabled(const QString& id, bool is_enabled);
	Q_INVOKABLE void set_name(const QString& id, const QString& name);
	Q_INVOKABLE void set_color(const QString& id, const QString& color);
	Q_INVOKABLE void remove(const QString& id);

	/// @brief Loads what was pasted to see whether it is a calendar.
	Q_INVOKABLE void check(const QString& link);
	/// @brief Saves the calendar that check() found, under this name.
	Q_INVOKABLE void add(const QString& name);
	/// @brief Forgets what was pasted.
	Q_INVOKABLE void cancel();

signals:
	void changed();
	void found_changed();

private:
	std::vector<Accounts::Account>     accounts_{};
	std::vector<Status::Entry>         status_{};
	bool                               has_file_error_{};
	Accounts::FileError                file_error_{};
	QFileSystemWatcher                 watcher_{};
	QTimer                             read_timer_{};
	QTimer                             age_timer_{};
	Step                               step_{Step::Paste};
	QString                            add_problem_{};
	Accounts::Account                  found_{};
	int                                found_events_{};
	uint64_t                           check_{};
	std::jthread                       thread_{};

	void read();
	void set_error(Accounts::FileError error);
	void fail(const QString& problem);
	template<typename T>
	void change(const QString& id, T&& apply);
};
