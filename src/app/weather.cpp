#include "app/weather.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <memory>
#include <utility>

#include <sys/timerfd.h>
#include <unistd.h>

#include "backend/calendar/feed.hpp"
#include "backend/calendar/status.hpp"
#include "backend/weather/cache.hpp"
#include "config/config.hpp"
#include "lyricsmpris/detail/http.hpp"
#include "utils/log.hpp"
#include "utils/worker.hpp"

using namespace std;
using namespace std::chrono;

namespace {

constexpr seconds k_start_delay{3};
constexpr seconds k_wake_delay{5}; // the network needs a moment too
constexpr seconds k_refresh{30min};
constexpr seconds k_fresh{10min};
constexpr seconds k_stale{90min};
constexpr seconds k_first_retry{1min}; // doubles until it is k_refresh
constexpr size_t  k_week{7};
constexpr seconds k_retry_pause{15};   // opening the page over and over asks the server no more often than this

struct Loaded {
	OpenMeteo::Forecast forecast_{};
	sys_seconds         updated_{};
};

void (*listener)(){};
optional<OpenMeteo::Place>            place{};
optional<Loaded>                      loaded{};
Feed::Result                          result{Feed::Result::Ok};
unique_ptr<LyricsMpris::Detail::Http> http{};
Utils::Worker                         worker{};
Utils::Worker                         searcher{}; // apart, as an answer may take seconds
uint64_t                              last_search{};
seconds                               retry{k_first_retry};
optional<steady_clock::time_point>    tried{};
uint64_t                              request{}; // what is being downloaded or read; 0 for nothing
uint64_t                              last_request{};

// Set to the clock on the wall, so it also ends when the computer wakes up: then, and when somebody sets the clock, the
// kernel cancels it. That is the only sign of a wake-up needed, and it costs nothing.
int fd{-1};

sys_seconds get_now() {
	return floor<seconds>(system_clock::now());
}

void tell() {
	if(listener)
		listener();
}

void plan(seconds delay) {
	if(fd == -1 && place) {
		fd = timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC | TFD_NONBLOCK);
		if(fd == -1) {
			Log::logger(Log::LogLevel::Error, "Weather: timerfd_create failed: {}", strerror(errno));
			return;
		}
	}
	if(!place) {
		if(fd != -1)
			close(exchange(fd, -1));
		return;
	}
	itimerspec spec{};
	spec.it_value.tv_sec = (get_now() + max(delay, 1s)).time_since_epoch().count();
	if(timerfd_settime(fd, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &spec, nullptr) == -1 && errno != ECANCELED)
		Log::logger(Log::LogLevel::Error, "Weather: timerfd_settime failed: {}", strerror(errno));
}

void finish(Feed::Result arg_result) {
	request = 0;
	const bool is_ok{arg_result == Feed::Result::Ok};
	if(const Feed::Result before{exchange(result, arg_result)}; !is_ok && arg_result != before)
		Log::logger(Log::LogLevel::Warning, "Weather: did not load ({})", Feed::to_string(arg_result));
	plan(is_ok ? k_refresh : retry);
	retry = is_ok ? k_first_retry : min(retry * 2, k_refresh);
	tell();
}

void load() {
	if(!place || request != 0)
		return;
	if(!http)
		http = Feed::make_client();
	tried   = steady_clock::now();
	request = ++last_request;
	if(!http || !http->enqueue(Feed::make_request(request, OpenMeteo::make_forecast_link(*place))))
		finish(Feed::Result::Failed);
}

void read(LyricsMpris::Detail::HttpResponse&& response) {
	worker.post([id = response.id_, body = std::move(response.body_), place = *place, now = get_now()](
					const stop_token&) -> Utils::Worker::Finish {
		auto forecast{OpenMeteo::parse_forecast(body)};
		if(forecast)
			WeatherCache::save(place, now, body);
		return [id, now, forecast = std::move(forecast)]() mutable {
			if(id != request)
				return; // another city meanwhile
			if(forecast)
				loaded = Loaded{.forecast_ = std::move(*forecast), .updated_ = now};
			finish(forecast ? Feed::Result::Ok : Feed::Result::Failed);
		};
	});
}

void read_cache() {
	worker.post([](const stop_token&) -> Utils::Worker::Finish {
		return [entry = WeatherCache::load()]() mutable {
			if(!entry || loaded || place != entry->place_)
				return;
			const seconds age{get_now() - entry->updated_};
			loaded = Loaded{.forecast_ = std::move(entry->forecast_), .updated_ = entry->updated_};
			const bool is_whole{loaded->forecast_.days_.size() >= k_week}; // an older version asked for less
			if(request == 0 && is_whole && age >= 0s && age < k_refresh)
				plan(k_refresh - age);
			tell();
		};
	});
}

optional<OpenMeteo::Place> read_place() {
	const Config::AnglandConfig& config{Config::get_config()};
	if(config.weather_city.empty())
		return {};
	return OpenMeteo::Place{.latitude_ = config.weather_latitude, .longitude_ = config.weather_longitude};
}

}

namespace Weather {

void init(void (*arg_listener)()) {
	listener = arg_listener;
	place    = read_place();
	if(!place)
		return;
	plan(k_start_delay);
	read_cache();
}

void shutdown() {
	listener = nullptr;
	http.reset();
	searcher.stop();
	worker.stop();
	if(fd != -1)
		close(exchange(fd, -1));
}

void apply_config() {
	const auto next{read_place()};
	if(next == place) {
		tell(); // the unit or the name may be new
		return;
	}
	place   = next;
	request = 0;
	http.reset();
	loaded.reset();
	result = Feed::Result::Ok;
	retry  = k_first_retry;
	if(place)
		load();
	else
		plan({});
	tell();
}

void refresh() {
	if(!place || (loaded && result == Feed::Result::Ok && get_age() < k_fresh) ||
		(tried && steady_clock::now() - *tried < k_retry_pause))
		return;
	load();
}

void find_cities(string name, void (*on_done)(Cities cities)) {
	searcher.post([name = std::move(name), on_done, id = ++last_search](const stop_token& token) -> Utils::Worker::Finish {
		auto   found{OpenMeteo::search(name, token)};
		Cities cities{};
		if(found)
			cities = std::move(*found);
		return [on_done, id, cities = std::move(cities)]() mutable {
			if(id == last_search)
				on_done(std::move(cities));
		};
	});
}

void use_city(const OpenMeteo::City& city) {
	worker.post([city](const stop_token&) -> Utils::Worker::Finish {
		if(!Config::change([&city](Config::AnglandConfig& c) {
			   c.weather_city      = city.name_;
			   c.weather_latitude  = city.place_.latitude_;
			   c.weather_longitude = city.place_.longitude_;
		   }))
			Log::logger(Log::LogLevel::Warning, "Weather: the city could not be saved");
		return {};
	});
}

void toggle_unit() {
	worker.post([](const stop_token&) -> Utils::Worker::Finish {
		if(!Config::change([](Config::AnglandConfig& c) { c.weather_fahrenheit = !c.weather_fahrenheit; }))
			Log::logger(Log::LogLevel::Warning, "Weather: the unit could not be saved");
		return {};
	});
}

bool has_place() {
	return place.has_value();
}

const OpenMeteo::Forecast* get_forecast() {
	return loaded ? &loaded->forecast_ : nullptr;
}

seconds get_age() {
	return loaded ? max(seconds{get_now() - loaded->updated_}, 0s) : 0s; // below zero the clock was set back
}

bool is_stale() {
	return loaded && get_age() >= k_stale;
}

string get_note() {
	const string age{loaded ? Status::format_age(get_age()) : string{}};
	if(result == Feed::Result::Ok || result == Feed::Result::Unchanged)
		return loaded ? "Updated " + age : string{};
	const string_view reason{result == Feed::Result::Offline ? "Offline" : "Not updated"};
	return loaded ? string{reason} + " · " + age : string{reason};
}

string format_temperature(float celsius) {
	return OpenMeteo::format_temperature(celsius, Config::get_config().weather_fahrenheit);
}

void append_poll_fds(vector<pollfd>& out) {
	out.push_back({.fd = fd, .events = POLLIN, .revents = 0});
	for(const Utils::Worker* const w : {&worker, &searcher})
		if(w->get_fd() != -1)
			out.push_back({.fd = w->get_fd(), .events = POLLIN, .revents = 0});
	if(http) {
		const auto fds{http->get_poll_fds()};
		out.insert(out.end(), fds.begin(), fds.end());
	}
}

optional<steady_clock::time_point> get_next_deadline() {
	return http ? http->get_deadline() : nullopt;
}

void process(span<const pollfd> ready) {
	if(fd != -1 && ranges::any_of(ready, [](const pollfd& p) { return p.fd == fd && p.revents != 0; })) {
		uint64_t count{};
		if(::read(fd, &count, sizeof(count)) == static_cast<ssize_t>(sizeof(count)))
			load();
		else if(errno == ECANCELED)
			plan(k_wake_delay);
	}
	for(Utils::Worker* const w : {&worker, &searcher})
		if(ranges::any_of(ready, [w](const pollfd& p) { return p.fd == w->get_fd() && p.revents != 0; }))
			w->process();
	if(!http)
		return;
	auto responses{http->process(ready, steady_clock::now())};
	if(!responses) {
		http.reset();
		if(request != 0)
			finish(Feed::Result::Failed);
		return;
	}
	for(auto& response : *responses) {
		if(response.id_ != request)
			continue;
		if(const Feed::Result judged{Feed::judge(response)}; judged == Feed::Result::Ok)
			read(std::move(response));
		else
			finish(judged);
	}
	// curl and its connection hold about a megabyte; nobody needs them for the next half hour.
	if(http && !http->is_busy())
		http.reset();
}

}
