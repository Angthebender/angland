#include "weather_store.hpp"

#include <QMetaObject>
#include <QVariantMap>
#include <string>
#include <utility>

namespace {

constexpr qsizetype k_max_query{80};

}

WeatherStore::WeatherStore(QObject* parent) :
	QObject{parent} {}

WeatherStore::~WeatherStore() {
	thread_.request_stop(); // the jthread waits for it, at most a second
}

QVariantList WeatherStore::get_cities() const {
	QVariantList out{};
	for(const OpenMeteo::City& city : cities_)
		out.append(QVariantMap{
			{"name", QString::fromStdString(city.name_)},
			{"region", QString::fromStdString(city.region_)},
			{"latitude", city.place_.latitude_},
			{"longitude", city.place_.longitude_},
		});
	return out;
}

void WeatherStore::search(const QString& name) {
	const QString query{name.trimmed().left(k_max_query)};
	cancel();
	if(query.isEmpty())
		return;
	is_searching_ = true;
	emit changed();
	thread_ = std::jthread{[this, id = search_, query](const std::stop_token& stop) {
		auto found{OpenMeteo::search(query.toStdString(), stop)};
		if(stop.stop_requested())
			return;
		QMetaObject::invokeMethod(
			this,
			[this, id, query, found = std::move(found)]() mutable {
				if(id != search_)
					return;
				is_searching_ = false;
				if(!found)
					problem_ = found.error() == Feed::Result::Offline
						? "The search can’t be reached. Check your connection and try again."
						: "The search has a problem. Try again later.";
				else if(found->empty())
					problem_ = QString{"There is no city called “%1”. Check the spelling."}.arg(query);
				else
					cities_ = std::move(*found);
				emit changed();
			},
			Qt::QueuedConnection);
	}};
}

void WeatherStore::cancel() {
	++search_;
	thread_.request_stop();
	is_searching_ = false;
	problem_.clear();
	cities_.clear();
	emit changed();
}
