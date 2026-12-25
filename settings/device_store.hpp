#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <vector>

#include <QtQml/qqmlregistration.h>

#include "backend/devices/recent.hpp"

/// @brief The devices page: what the island has seen, from the file it keeps while it runs.
class DeviceStore : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON

	// One map per device: key, name, icon. The icon is the one it gets without a choice of the user.
	Q_PROPERTY(QVariantList devices READ get_devices NOTIFY changed)
	// One map per icon: icon, label.
	Q_PROPERTY(QVariantList icons READ get_icons CONSTANT)

public:
	explicit DeviceStore(QObject* parent = nullptr);

	QVariantList        get_devices() const;
	static QVariantList get_icons();

signals:
	void changed();

private:
	std::vector<Recent::Entry> devices_{};
	QFileSystemWatcher         watcher_{};
	QTimer                     read_timer_{};

	void read();
};
