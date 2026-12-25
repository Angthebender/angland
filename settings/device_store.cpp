#include "device_store.hpp"

#include <filesystem>
#include <QVariantMap>
#include <string>

namespace {

constexpr int k_read_delay_ms{60};

QString to_text(std::string_view text) {
	return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

}

DeviceStore::DeviceStore(QObject* parent) :
	QObject{parent} {
	read_timer_.setSingleShot(true);
	read_timer_.setInterval(k_read_delay_ms);
	connect(&read_timer_, &QTimer::timeout, this, &DeviceStore::read);
	const auto on_disk_change{[this] { read_timer_.start(); }};
	connect(&watcher_, &QFileSystemWatcher::fileChanged, this, on_disk_change);
	connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, on_disk_change);
	read();
}

QVariantList DeviceStore::get_devices() const {
	QVariantList out{};
	for(const Recent::Entry& entry : devices_)
		out.append(QVariantMap{
			{"key", to_text(entry.key_)},
			{"name", to_text(entry.name_)},
			{"icon", to_text(Devices::get_name(entry.kind_))},
		});
	return out;
}

QVariantList DeviceStore::get_icons() {
	QVariantList out{};
	for(size_t i{}; i < Devices::k_kind_count; ++i) {
		const auto kind{static_cast<Devices::Kind>(i)};
		out.append(QVariantMap{{"icon", to_text(Devices::get_name(kind))}, {"label", to_text(Devices::get_label(kind))}});
	}
	return out;
}

void DeviceStore::read() {
	devices_ = Recent::load();
	// The file is replaced, not written into, so it has to be watched anew; without one, its folder tells.
	if(const std::filesystem::path file{Recent::get_path()};
		!file.empty() && !watcher_.addPath(QString::fromStdString(file.string())))
		watcher_.addPath(QString::fromStdString(file.parent_path().string()));
	emit changed();
}
