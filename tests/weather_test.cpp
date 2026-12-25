#include <cstdlib>
#include <filesystem>
#include <format>
#include <print>
#include <source_location>
#include <string>
#include <string_view>

#include <sys/stat.h>

#include "backend/weather/cache.hpp"
#include "backend/weather/open_meteo.hpp"

using namespace std;
using namespace std::chrono;

namespace {

int failures{};

void check(bool is_true, string_view what, source_location at = source_location::current()) {
	if(is_true)
		return;
	++failures;
	println(stderr, "{}:{}: {}", at.file_name(), at.line(), what);
}

#define CHECK(...) check((__VA_ARGS__), #__VA_ARGS__)

// Two days in a place at UTC+1: midnight is 23:00 UTC. The chance of rain is the hour's number, some unknown.
string make_answer() {
	constexpr int64_t k_midnight{1'798'066'800};
	string            time{}, temperature{}, code{}, is_day{}, rain{};
	for(int i{}; i < 48; ++i) {
		const char* const comma{i ? "," : ""};
		time += format("{}{}", comma, k_midnight + i * 3600);
		temperature += format("{}{}.4", comma, i);
		code += format("{}{}", comma, i % 4);
		is_day += format("{}{}", comma, i % 24 > 8 && i % 24 < 17 ? 1 : 0);
		rain += i == 5 ? format("{}null", comma) : format("{}{}", comma, i);
	}
	return format(
		R"({{"utc_offset_seconds":3600,"unknown":[1],"current":{{"time":1,"temperature_2m":-0.4,"apparent_temperature":-3.6,"weather_code":80,"is_day":0}},"hourly":{{"time":[{}],"temperature_2m":[{}],"weather_code":[{}],"is_day":[{}],"precipitation_probability":[{}]}},"daily":{{"time":[{},{}],"temperature_2m_max":[9.5,11.0],"temperature_2m_min":[2.0,3.0],"weather_code":[61,null],"precipitation_probability_max":[70]}}}})",
		time, temperature, code, is_day, rain, k_midnight, k_midnight + 86'400);
}

constexpr sys_seconds k_midnight{seconds{1'798'066'800}};

void test_forecast() {
	const auto forecast{OpenMeteo::parse_forecast(make_answer())};
	CHECK(forecast.has_value());
	if(!forecast)
		return;
	CHECK(forecast->offset_ == 1h);
	CHECK(forecast->code_ == 80 && !forecast->is_day_);
	CHECK(forecast->hours_.size() == 48 && forecast->days_.size() == 2);
	CHECK(!forecast->hours_[5].rain_ && forecast->hours_[6].rain_ == 6);

	const auto noon{OpenMeteo::get_outlook(*forecast, k_midnight + 12h + 10min, 6)};
	CHECK(noon.day_ && noon.day_->high_ == 9.5f);
	CHECK(noon.hours_.size() == 6 && noon.hours_.front().time_ == k_midnight + 13h);
	CHECK(noon.rain_ == 24); // up to midnight, whose number is that of the hour before it

	const auto late{OpenMeteo::get_outlook(*forecast, k_midnight + 23h + 30min, 6)};
	CHECK(late.day_ && late.day_->high_ == 9.5f);
	CHECK(late.rain_ == 24);
	CHECK(late.hours_.front().time_ == k_midnight + 24h);

	const auto next{OpenMeteo::get_outlook(*forecast, k_midnight + 24h, 6)};
	CHECK(next.day_ && next.day_->high_ == 11.f);

	CHECK(OpenMeteo::get_week(*forecast, k_midnight + 12h).size() == 2);
	CHECK(OpenMeteo::get_week(*forecast, k_midnight + 24h).size() == 1); // today comes first
	CHECK(OpenMeteo::get_week(*forecast, k_midnight - 1h).size() == 2);
	CHECK(OpenMeteo::get_week(*forecast, k_midnight + days{9}).empty()); // too old to call any day today
	CHECK(OpenMeteo::get_week({}, k_midnight).empty());
	CHECK(forecast->days_[0].code_ == 61 && forecast->days_[0].rain_ == 70);
	CHECK(!forecast->days_[1].code_ && !forecast->days_[1].rain_); // unknown stays unknown

	// Offline for days: the last day stays, there are no hours to come and no chance is made up.
	const auto old{OpenMeteo::get_outlook(*forecast, k_midnight + days{9}, 6)};
	CHECK(old.day_ && old.day_->high_ == 11.f);
	CHECK(old.hours_.empty() && !old.rain_);
}

void test_broken() {
	CHECK(!OpenMeteo::parse_forecast(""));
	CHECK(!OpenMeteo::parse_forecast("<html>"));
	CHECK(!OpenMeteo::parse_forecast(R"({"error":true,"reason":"no"})"));
	CHECK(!OpenMeteo::parse_forecast(R"({"current":{"temperature_2m":null,"apparent_temperature":1,"weather_code":1}})"));
	const auto uneven{OpenMeteo::parse_forecast(
		R"({"current":{"temperature_2m":1,"apparent_temperature":1,"weather_code":999},"hourly":{"time":[1,2,3],"temperature_2m":[1],"weather_code":[1,2],"is_day":[1,1,1]}})")};
	CHECK(uneven && uneven->hours_.size() == 1 && uneven->days_.empty());
	CHECK(uneven && !OpenMeteo::get_outlook(*uneven, {}, 6).day_);
}

void test_cities() {
	const auto cities{OpenMeteo::parse_cities(
		R"({"results":[{"id":1,"name":"Paris","latitude":48.85,"longitude":2.35,"country":"France","admin1":"Île-de-France"},{"name":"Nowhere","latitude":948.0,"longitude":2.0},{"name":"Atoll","latitude":1.0,"longitude":2.0,"country":"Kiribati"}]})")};
	CHECK(cities && cities->size() == 2);
	if(cities && cities->size() == 2) {
		CHECK(cities->front().region_ == "Île-de-France, France");
		CHECK(cities->back().region_ == "Kiribati");
	}
	CHECK(OpenMeteo::parse_cities(R"({"generationtime_ms":0.1})")->empty());
	CHECK(!OpenMeteo::parse_cities("no"));
}

void test_looks() {
	for(int code{}; code < 256; ++code)
		for(const bool is_day : {true, false}) {
			const auto icon{OpenMeteo::get_icon(static_cast<uint8_t>(code), is_day)};
			CHECK(filesystem::exists(format("{}/{}.png", WEATHER_ICONS, icon)));
			CHECK(!OpenMeteo::describe(static_cast<uint8_t>(code), is_day).empty());
		}
	CHECK(OpenMeteo::describe(0, true) == "Sunny" && OpenMeteo::describe(0, false) == "Clear");
	CHECK(OpenMeteo::get_icon(81, false) == "showers-night");
	CHECK(OpenMeteo::format_temperature(-.4f, false) == "0°");
	CHECK(OpenMeteo::format_temperature(21.5f, true) == "71°");
	CHECK(OpenMeteo::format_temperature(-40.f, true) == "-40°");
	CHECK(OpenMeteo::make_forecast_link({48.85341, -2.3488}).contains("latitude=48.85&longitude=-2.35&"));
	CHECK(OpenMeteo::make_forecast_link({}).contains("forecast_days=8"));
}

void test_cache() {
	char folder[]{"/tmp/angland-weather-XXXXXX"};
	if(!mkdtemp(folder)) {
		CHECK(false);
		return;
	}
	setenv("XDG_CACHE_HOME", folder, 1);
	CHECK(!WeatherCache::load());
	const OpenMeteo::Place place{48.85341, 2.3488};
	CHECK(WeatherCache::save(place, k_midnight, make_answer()));
	const auto entry{WeatherCache::load()};
	CHECK(entry && entry->place_ == place && entry->updated_ == k_midnight && entry->forecast_.hours_.size() == 48);
	struct stat info{};
	CHECK(stat(WeatherCache::get_path().c_str(), &info) == 0 && (info.st_mode & 0777) == 0600);
	CHECK(WeatherCache::save(place, k_midnight, "[]"));
	CHECK(!WeatherCache::load());
	filesystem::remove_all(folder);
}

}

int main() {
	test_forecast();
	test_broken();
	test_cities();
	test_looks();
	test_cache();
	if(failures == 0)
		println("weather: all passed");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
