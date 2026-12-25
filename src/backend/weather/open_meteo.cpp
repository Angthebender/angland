#include "backend/weather/open_meteo.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

#include <glaze/json/read.hpp>

#include "backend/calendar/ics.hpp"
#include "lyricsmpris/detail/http.hpp"

using namespace std;
using namespace std::chrono;

namespace OpenMeteo {

// The answers as they arrive; names are the service's.
struct WireNow {
	optional<float> temperature_2m{};
	optional<float> apparent_temperature{};
	optional<int>   weather_code{};
	optional<int>   is_day{};
};

struct WireHours {
	vector<int64_t>         time{};
	vector<optional<float>> temperature_2m{};
	vector<optional<int>>   weather_code{};
	vector<optional<int>>   is_day{};
	vector<optional<int>>   precipitation_probability{};
};

struct WireDays {
	vector<int64_t>         time{};
	vector<optional<float>> temperature_2m_max{};
	vector<optional<float>> temperature_2m_min{};
	vector<optional<int>>   weather_code{};
	vector<optional<int>>   precipitation_probability_max{};
};

struct WireForecast {
	int64_t   utc_offset_seconds{};
	WireNow   current{};
	WireHours hourly{};
	WireDays  daily{};
};

struct WireCity {
	string name{};
	double latitude{};
	double longitude{};
	string country{};
	string admin1{};
};

struct WireCities {
	vector<WireCity> results{};
};

namespace {

constexpr glz::opts k_read_opts{.error_on_unknown_keys = false};
constexpr size_t    k_max_name{60};

/// @brief One row of the table of WMO codes; `night_` is empty where the sky cannot be seen anyway.
struct Look {
	uint8_t     code_{};
	string_view name_{};
	string_view icon_{};
	string_view night_{};
};

constexpr array k_looks{
	Look{0, "Clear", "clear-day", "clear-night"},
	Look{1, "Mostly Clear", "partly-day", "partly-night"},
	Look{2, "Partly Cloudy", "partly-day", "partly-night"},
	Look{3, "Cloudy", "cloudy", {}},
	Look{45, "Fog", "fog", {}},
	Look{48, "Freezing Fog", "fog", {}},
	Look{51, "Light Drizzle", "drizzle", {}},
	Look{53, "Drizzle", "drizzle", {}},
	Look{55, "Heavy Drizzle", "drizzle", {}},
	Look{56, "Freezing Drizzle", "sleet", {}},
	Look{57, "Freezing Drizzle", "sleet", {}},
	Look{61, "Light Rain", "rain", {}},
	Look{63, "Rain", "rain", {}},
	Look{65, "Heavy Rain", "rain", {}},
	Look{66, "Freezing Rain", "sleet", {}},
	Look{67, "Freezing Rain", "sleet", {}},
	Look{71, "Light Snow", "snow", {}},
	Look{73, "Snow", "snow", {}},
	Look{75, "Heavy Snow", "snow", {}},
	Look{77, "Snow Grains", "snow", {}},
	Look{80, "Light Showers", "showers-day", "showers-night"},
	Look{81, "Showers", "showers-day", "showers-night"},
	Look{82, "Heavy Showers", "showers-day", "showers-night"},
	Look{85, "Snow Showers", "flurries-day", "flurries-night"},
	Look{86, "Heavy Snow Showers", "flurries-day", "flurries-night"},
	Look{95, "Thunderstorm", "thunder", {}},
	Look{96, "Thunderstorm, Hail", "thunder", {}},
	Look{99, "Thunderstorm, Hail", "thunder", {}},
};

const Look& find_look(uint8_t code) {
	// The codes are sorted; one we do not know is a stronger form of the one before it.
	const auto it{ranges::upper_bound(k_looks, code, {}, &Look::code_)};
	return it == k_looks.begin() ? k_looks.front() : *prev(it);
}

uint8_t to_byte(int value) {
	return static_cast<uint8_t>(clamp(value, 0, 255));
}

string escape(string_view text) {
	string out{};
	for(const char c : text) {
		const bool is_plain{(c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')};
		out += is_plain ? string{c} : format("%{:02X}", static_cast<unsigned char>(c));
	}
	return out;
}

}

string make_forecast_link(const Place& place) {
	return format(
		"https://api.open-meteo.com/v1/forecast?latitude={:.2f}&longitude={:.2f}"
		"&current=temperature_2m,apparent_temperature,weather_code,is_day"
		"&hourly=temperature_2m,weather_code,is_day,precipitation_probability"
		"&daily=temperature_2m_max,temperature_2m_min,weather_code,precipitation_probability_max&forecast_days=8&timezone=auto&timeformat=unixtime",
		clamp(place.latitude_, -90., 90.),
		clamp(place.longitude_, -180., 180.));
}

optional<Forecast> parse_forecast(string_view json) {
	WireForecast wire{};
	if(glz::read<k_read_opts>(wire, json))
		return {};
	const WireNow& now{wire.current};
	if(!now.temperature_2m || !now.apparent_temperature || !now.weather_code)
		return {};
	Forecast out{
		.offset_      = seconds{wire.utc_offset_seconds},
		.temperature_ = *now.temperature_2m,
		.feels_like_  = *now.apparent_temperature,
		.code_        = to_byte(*now.weather_code),
		.is_day_      = now.is_day.value_or(1) != 0,
	};
	const WireHours& hours{wire.hourly};
	const size_t     hour_count{
		min({hours.time.size(), hours.temperature_2m.size(), hours.weather_code.size(), hours.is_day.size()})};
	for(size_t i{}; i < hour_count; ++i) {
		if(!hours.temperature_2m[i] || !hours.weather_code[i])
			continue;
		Hour hour{
			.time_        = sys_seconds{seconds{hours.time[i]}},
			.temperature_ = *hours.temperature_2m[i],
			.code_        = to_byte(*hours.weather_code[i]),
			.is_day_      = hours.is_day[i].value_or(1) != 0,
		};
		if(i < hours.precipitation_probability.size() && hours.precipitation_probability[i])
			hour.rain_ = static_cast<uint8_t>(clamp(*hours.precipitation_probability[i], 0, 100));
		out.hours_.push_back(hour);
	}
	const WireDays& days{wire.daily};
	const size_t    day_count{min({days.time.size(), days.temperature_2m_max.size(), days.temperature_2m_min.size()})};
	for(size_t i{}; i < day_count; ++i)
		if(days.temperature_2m_max[i] && days.temperature_2m_min[i]) {
			Day day{.start_ = sys_seconds{seconds{days.time[i]}},
				.high_      = *days.temperature_2m_max[i],
				.low_       = *days.temperature_2m_min[i]};
			if(i < days.weather_code.size() && days.weather_code[i])
				day.code_ = to_byte(*days.weather_code[i]);
			if(i < days.precipitation_probability_max.size() && days.precipitation_probability_max[i])
				day.rain_ = static_cast<uint8_t>(clamp(*days.precipitation_probability_max[i], 0, 100));
			out.days_.push_back(day);
		}
	return out;
}

Outlook get_outlook(const Forecast& forecast, sys_seconds now, size_t count) {
	Outlook out{};
	for(const Day& day : forecast.days_)
		if(!out.day_ || day.start_ <= now)
			out.day_ = day;
	const auto local_day{[&](sys_seconds time) { return floor<days>(time + forecast.offset_); }};
	for(const Hour& hour : forecast.hours_) {
		// The chance of an hour is that of the hour before its time.
		if(hour.time_ <= now)
			continue;
		if(hour.rain_ && local_day(hour.time_ - 1s) == local_day(now))
			out.rain_ = max(out.rain_.value_or(0), *hour.rain_);
		if(out.hours_.size() < count)
			out.hours_.push_back(hour);
	}
	return out;
}

span<const Day> get_week(const Forecast& forecast, sys_seconds now) {
	const span<const Day> all{forecast.days_};
	const auto next{ranges::find_if(all, [now](const Day& day) { return day.start_ > now; })};
	const auto from{next == all.begin() ? next : prev(next)};
	// The last day has no next one to end it. A day has 25 hours at most.
	if(next == all.end() && from != next && now >= from->start_ + 25h)
		return {};
	return all.subspan(static_cast<size_t>(from - all.begin()));
}

optional<vector<City>> parse_cities(string_view json) {
	WireCities wire{};
	if(glz::read<k_read_opts>(wire, json))
		return {};
	vector<City> out{};
	for(const WireCity& city : wire.results) {
		if(city.name.empty() || abs(city.latitude) > 90. || abs(city.longitude) > 180.)
			continue;
		// Shown as they are, so nothing in them may break a line.
		string       region{Ics::clean_line(city.admin1, k_max_name)};
		const string country{Ics::clean_line(city.country, k_max_name)};
		if(!region.empty() && !country.empty())
			region += ", ";
		out.push_back({.name_ = Ics::clean_line(city.name, k_max_name),
			.region_          = region + country,
			.place_           = {.latitude_ = city.latitude, .longitude_ = city.longitude}});
	}
	return out;
}

expected<vector<City>, Feed::Result> search(string_view name, stop_token stop) {
	const auto answer{Feed::download(
		"https://geocoding-api.open-meteo.com/v1/search?count=5&language=en&format=json&name=" + escape(name),
		std::move(stop))};
	if(!answer)
		return unexpected(answer.error());
	auto cities{parse_cities(*answer)};
	if(!cities)
		return unexpected(Feed::Result::Failed);
	return std::move(*cities);
}

string_view describe(uint8_t code, bool is_day) {
	const Look& look{find_look(code)};
	return code == 0 && is_day ? "Sunny" : look.name_;
}

string_view get_icon(uint8_t code, bool is_day) {
	const Look& look{find_look(code)};
	return is_day || look.night_.empty() ? look.icon_ : look.night_;
}

string format_temperature(float celsius, bool is_fahrenheit) {
	// Through an integer, so that nothing reads "-0°".
	return format("{}°", lround(is_fahrenheit ? celsius * 1.8f + 32.f : celsius));
}

}
