#pragma once

#include <cstdint>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <thread>
#include <vector>

#include <QtQml/qqmlregistration.h>

#include "backend/weather/open_meteo.hpp"

/// @brief Finds the city for the weather page. What is typed goes to open-meteo.com, only when the user asks for it.
class WeatherStore : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON

	// One map per city found: name, region, latitude, longitude.
	Q_PROPERTY(QVariantList cities READ get_cities NOTIFY changed)
	Q_PROPERTY(bool is_searching READ is_searching NOTIFY changed)
	Q_PROPERTY(QString problem READ get_problem NOTIFY changed)

public:
	explicit WeatherStore(QObject* parent = nullptr);
	~WeatherStore() override;

	QVariantList get_cities() const;

	bool is_searching() const { return is_searching_; }

	QString get_problem() const { return problem_; }

	/// @brief Looks for cities of this name.
	Q_INVOKABLE void search(const QString& name);
	/// @brief Forgets what was found.
	Q_INVOKABLE void cancel();

signals:
	void changed();

private:
	std::vector<OpenMeteo::City> cities_{};
	bool                         is_searching_{};
	QString                      problem_{};
	uint64_t                     search_{};
	std::jthread                 thread_{};
};
