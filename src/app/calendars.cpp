#include "app/calendars.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <tuple>
#include <utility>

#include "app/API.hpp"
#include "app/views/panel.hpp"
#include "backend/calendar/accounts.hpp"
#include "backend/calendar/feed.hpp"
#include "backend/calendar/status.hpp"
#include "backend/timer.hpp"
#include "config/config.hpp"
#include "lyricsmpris/detail/http.hpp"
#include "utils/log.hpp"
#include "utils/worker.hpp"

using namespace std;
using namespace std::chrono;

namespace {

constexpr auto   k_start_delay{3s};
constexpr auto   k_refresh{30min};
constexpr auto   k_stale{10min};
constexpr auto   k_first_retry{1min}; // doubles until it is k_refresh
constexpr auto   k_retry_pause{15s};  // opening the page over and over asks no server more often than this
constexpr size_t k_max_months{6};

struct Source {
	Accounts::Account                  account_{};
	Color                              color_{};
	shared_ptr<const Ics::Calendar>    events_{};
	string                             etag_{};
	string                             last_modified_{};
	Feed::Result                       result_{Feed::Result::Ok};
	optional<system_clock::time_point> updated_{};
	optional<steady_clock::time_point> tried_{};
	uint64_t                           request_{}; // what is being downloaded or read for it; 0 for nothing
};

static_assert(Calendars::k_max == Accounts::k_max);

struct Shown {
	shared_ptr<const Calendars::Month> month_{};
	uint64_t                           revision_{}; // of the events it was, or is being, made from
};

void (*listener)(){};
vector<Source>                        sources{};
unique_ptr<LyricsMpris::Detail::Http> http{};
Utils::Worker                         worker{};
Timer::EventHandle                    next_load{};
minutes                               retry{k_first_retry};
map<year_month, Shown>                worked_out{}; // months
uint64_t                              revision{1};  // of all events together
uint64_t                              next_request{1};
bool                                  is_hint_dismissed{};

/// @brief What the user made. A file that cannot be read is left alone: it may hold more than we know.
struct Mine {
	vector<Own::Event>              events_{};
	shared_ptr<const Ics::Calendar> calendar_{};
	bool                            is_usable_{};
	bool                            is_unsaved_{}; // the disk does not have it yet
	bool                            has_failed_{};
};

Mine mine{};

bool is_failure(Feed::Result result) {
	return result != Feed::Result::Ok && result != Feed::Result::Unchanged;
}

bool is_busy() {
	return ranges::any_of(sources, [](const Source& s) { return s.request_ != 0; });
}

Source* find_source(uint64_t request) {
	const auto it{ranges::find(sources, request, &Source::request_)};
	return it == sources.end() ? nullptr : &*it;
}

void tell() {
	vector<Status::Entry> entries{};
	for(const Source& s : sources)
		if(s.account_.is_enabled_)
			entries.push_back(
				{.id_ = s.account_.id_, .result_ = s.result_, .updated_ = s.updated_, .is_loading_ = s.request_ != 0});
	if(entries.empty())
		Status::remove();
	else
		Status::save(entries);
	if(listener)
		listener();
}

void load(bool is_everything);

// The one timer of this file; it exists only while a calendar is connected.
void plan(microseconds delay) {
	Api::cancel_event(next_load);
	next_load = {};
	if(!Calendars::has_calendars())
		return;
	next_load = Api::push_event(
		delay,
		[] {
			next_load = {};
			load(true);
		},
		0.f);
}

void plan_next() {
	const bool is_offline{ranges::any_of(sources,
		[](const Source& s) { return s.account_.is_enabled_ && s.result_ == Feed::Result::Offline; })};
	plan(is_offline ? retry : k_refresh);
	retry = is_offline ? min(retry * 2, k_refresh) : k_first_retry;
}

// Something ended, well or not.
void finish(Source& source, Feed::Result result) {
	source.request_ = 0;
	const Feed::Result before{exchange(source.result_, result)};
	if(!is_failure(result))
		source.updated_ = system_clock::now();
	else if(result != before) // a night without a network is one line, not one for every try
		Log::logger(Log::LogLevel::Warning,
			"Calendars: calendar {} did not load ({})",
			source.account_.id_,
			Feed::to_string(result));
	if(!is_busy())
		plan_next();
	tell();
}

void read(Source& source, LyricsMpris::Detail::HttpResponse&& response) {
	worker.post([request = source.request_, response = std::move(response)](
					const stop_token& stop) mutable -> Utils::Worker::Finish {
		auto parsed{Ics::parse(response.body_, stop)};
		if(!parsed)
			return [request] {
				if(Source* const s{find_source(request)})
					finish(*s, Feed::Result::NotCalendar);
			};
		return [request,
				   etag          = std::move(response.etag_),
				   last_modified = std::move(response.last_modified_),
				   events        = make_shared<const Ics::Calendar>(std::move(*parsed))]() mutable {
			Source* const s{find_source(request)};
			if(!s)
				return; // removed or changed meanwhile
			s->events_        = std::move(events);
			s->etag_          = std::move(etag);
			s->last_modified_ = std::move(last_modified);
			++revision;
			finish(*s, Feed::Result::Ok);
		};
	});
}

void load(bool is_everything) {
	const auto now{steady_clock::now()};
	bool       has_started{};
	for(Source& source : sources) {
		if(!source.account_.is_enabled_ || source.request_ != 0)
			continue;
		if(!is_everything && source.updated_) {
			const auto age{system_clock::now() - *source.updated_};
			if(age >= 0s && age < k_stale && !is_failure(source.result_)) // below zero the clock was set back
				continue;
		}
		if(!is_everything && source.tried_ && now - *source.tried_ < k_retry_pause)
			continue;
		if(!http)
			http = Feed::make_client();
		source.tried_   = now;
		source.request_ = next_request++;
		auto request{Feed::make_request(source.request_, source.account_.link_)};
		if(source.events_) {
			request.etag_          = source.etag_;
			request.last_modified_ = source.last_modified_;
		}
		has_started = true;
		if(!http || !http->enqueue(std::move(request)))
			finish(source, Feed::Result::Failed);
	}
	if(!has_started)
		return;
	Api::cancel_event(next_load); // set again once all have answered
	next_load = {};
	if(is_busy())
		tell();
	else
		plan_next();
}

void work_out(year_month month) {
	Shown& shown{worked_out[month]};
	if(shown.revision_ == revision)
		return;
	shown.revision_ = revision;

	struct Part {
		shared_ptr<const Ics::Calendar> events_{};
		Color                           color_{};
		uint8_t                         calendar_{};
		vector<uint64_t>                ids_{}; // of the events, if they are the user's own
	};

	vector<Part> parts{};
	for(size_t i{}; i < sources.size(); ++i)
		if(sources[i].events_)
			parts.push_back(
				{.events_ = sources[i].events_, .color_ = sources[i].color_, .calendar_ = static_cast<uint8_t>(i)});
	if(mine.calendar_ && !mine.events_.empty()) {
		Part& own{parts.emplace_back(Part{.events_ = mine.calendar_, .color_ = Panel::k_accent, .calendar_ = Calendars::k_own})};
		for(const Own::Event& event : mine.events_)
			own.ids_.push_back(event.id_);
	}
	worker.post([month, revision = revision, parts = std::move(parts), zone = current_zone()](
					const stop_token& stop) mutable -> Utils::Worker::Finish {
		auto result{make_shared<Calendars::Month>()};
		for(Part& part : parts) {
			for(const Ics::Occurrence& o :
				Ics::expand(*part.events_, local_days{month / 1}, local_days{month / last}, *zone, stop)) {
				const Ics::Event& event{part.events_->events_[o.event_]};
				result->entries_.push_back({
					.title_      = event.title_.empty() ? string_view{"Untitled"} : string_view{event.title_},
					.location_   = event.location_,
					.link_       = event.link_,
					.color_      = part.color_,
					.calendar_   = part.calendar_,
					.own_id_     = part.ids_.empty() ? 0 : part.ids_[o.event_],
					.is_all_day_ = event.is_all_day_,
					.start_      = o.start_,
					.end_        = o.end_,
					.first_day_  = o.first_day_,
					.last_day_   = o.last_day_,
				});
			}
			result->owners_.push_back(std::move(part.events_));
		}
		ranges::sort(result->entries_, {}, [](const Calendars::Entry& e) {
			return tuple{!e.is_all_day_, e.start_, e.calendar_, e.title_};
		});
		return [month, revision, result = std::move(result)]() mutable {
			const auto it{worked_out.find(month)};
			if(it == worked_out.end() || it->second.revision_ != revision)
				return; // closed, or out of date before it was there
			it->second.month_ = std::move(result);
			if(listener)
				listener();
		};
	});
}

string_view describe(Accounts::FileError error) {
	switch(error) {
		case Accounts::FileError::Link:
			return "it is a symbolic link";
		case Accounts::FileError::Unreadable:
			return "no access";
		default:
			return "it is broken";
	}
}

void load_mine() {
	auto events{Own::load()};
	mine = {};
	if(!events) {
		mine.has_failed_ = true;
		Log::logger(Log::LogLevel::Warning, "Calendars: events.json is not used: {}", describe(events.error()));
		return;
	}
	mine.is_usable_ = true;
	mine.events_    = std::move(*events);
	mine.calendar_  = make_shared<const Ics::Calendar>(Own::to_calendar(mine.events_));
}

void change_mine() {
	mine.calendar_   = make_shared<const Ics::Calendar>(Own::to_calendar(mine.events_));
	mine.is_unsaved_ = true;
	++revision;
	worker.post([events = mine.events_, revision = revision](const stop_token&) -> Utils::Worker::Finish {
		return [revision, is_saved = Own::save(events)] {
			mine.has_failed_ = !is_saved;
			// Something newer is on its way to the disk otherwise.
			if(is_saved && revision == ::revision)
				mine.is_unsaved_ = false;
			if(!is_saved)
				Log::logger(Log::LogLevel::Warning, "Calendars: events.json could not be written");
			if(listener)
				listener();
		};
	});
	if(listener)
		listener();
}

}

namespace Calendars {

void init(void (*arg_listener)()) {
	load_mine();
	reload();
	plan(k_start_delay);
	listener = arg_listener;
}

void shutdown() {
	listener = nullptr;
	http.reset();
	worker.stop();
	if(mine.is_unsaved_)
		static_cast<void>(Own::save(mine.events_)); // the job for it may not have run
	mine = {};
	worked_out.clear();
	sources.clear();
	Status::remove();
}

void reload() {
	auto accounts{Accounts::load()};
	if(!accounts) {
		Log::logger(Log::LogLevel::Warning, "Calendars: calendars.json is not used: {}", describe(accounts.error()));
		return;
	}
	if(accounts->size() > Accounts::k_max)
		accounts->resize(Accounts::k_max);
	vector<Source> next{};
	bool           is_new{};
	for(Accounts::Account& account : *accounts) {
		// The settings app checked it; someone who edits the file by hand may not have.
		const auto link{Accounts::normalize_link(account.link_)};
		if(link)
			account.link_ = *link;
		const auto old{ranges::find_if(sources, [&](const Source& s) {
			return s.account_.id_ == account.id_ && s.account_.link_ == account.link_ && s.account_.is_enabled_ &&
				account.is_enabled_;
		})};
		Source     source{old == sources.end() ? Source{} : std::move(*old)};
		is_new |= account.is_enabled_ && old == sources.end();
		if(!link) {
			account.is_enabled_ = false;
			Log::logger(Log::LogLevel::Warning,
				"Calendars: the link of calendar {} is not an https address",
				account.id_);
		}
		source.color_   = Color::parse(account.color_).value_or(Color::k_white);
		source.account_ = std::move(account);
		next.push_back(std::move(source));
	}
	sources = std::move(next);
	++revision;
	if(!listener) // the start: loading waits a moment
		return;
	if(!has_calendars()) {
		http.reset();
		plan({});
	} else if(is_new) {
		load(false);
	} else if(!is_busy()) {
		plan_next(); // the one that was loading may have gone, and the timer waits for its answer
	}
	tell();
}

void refresh() {
	load(false);
}

bool has_calendars() {
	return ranges::any_of(sources, [](const Source& s) { return s.account_.is_enabled_; });
}

bool is_waiting() {
	return has_calendars() && ranges::none_of(sources,
		[](const Source& s) { return s.account_.is_enabled_ && (s.events_ || is_failure(s.result_)); });
}

shared_ptr<const Month> get_month(year_month month) {
	// The neighbors too, so that turning the page finds them ready.
	for(const int by : {0, 1, -1})
		work_out(month + chrono::months{by});
	while(worked_out.size() > k_max_months) {
		const auto first{worked_out.begin()};
		const auto last{prev(worked_out.end())};
		worked_out.erase(month - first->first > last->first - month ? first : last);
	}
	return worked_out[month].month_;
}

void release_months() {
	worked_out.clear();
}

optional<Own::Event> get_own(uint64_t id) {
	const auto it{ranges::find(mine.events_, id, &Own::Event::id_)};
	return it == mine.events_.end() ? nullopt : optional{*it};
}

void save_own(Own::Event event) {
	if(!mine.is_usable_)
		return;
	if(const auto it{ranges::find(mine.events_, event.id_, &Own::Event::id_)}; it != mine.events_.end()) {
		*it = std::move(event);
	} else {
		if(mine.events_.size() >= Own::k_max_events)
			return;
		event.id_ = 1;
		for(const Own::Event& e : mine.events_)
			event.id_ = max(event.id_, e.id_ + 1);
		mine.events_.push_back(std::move(event));
	}
	change_mine();
}

void remove_own(uint64_t id) {
	if(mine.is_usable_ && erase_if(mine.events_, [&](const Own::Event& e) { return e.id_ == id; }) > 0)
		change_mine();
}

Note get_note() {
	if(mine.has_failed_)
		return {.text_ = mine.is_usable_ ? "Your events could not be saved" : "Your events could not be read"};
	const Source*                      broken{};
	bool                               is_offline{};
	bool                               is_never{};
	optional<system_clock::time_point> oldest{};
	for(const Source& s : sources) {
		if(!s.account_.is_enabled_ || !is_failure(s.result_))
			continue;
		if(s.result_ != Feed::Result::Offline) {
			broken = broken ? broken : &s;
			continue;
		}
		is_offline = true;
		if(!s.updated_)
			is_never = true;
		else
			oldest = min(oldest.value_or(*s.updated_), *s.updated_);
	}
	if(is_offline) {
		if(is_never || !oldest)
			return {.text_ = "Offline. Events appear once you’re connected."};
		return {.text_ = format("Offline. Updated {}", Status::format_age(system_clock::now() - *oldest))};
	}
	if(!broken)
		return {};
	return {.text_ = format("“{}” doesn’t load. Check it in Settings", Ics::clean_line(broken->account_.name_, 40)),
		.is_link_problem_ = true};
}

bool is_hint_wanted() {
	return sources.empty() && !is_hint_dismissed && Config::get_config().calendar_hint;
}

void dismiss_hint() {
	is_hint_dismissed = true;
	worker.post([](const stop_token&) -> Utils::Worker::Finish {
		static_cast<void>(Config::change([](Config::AnglandConfig& c) { c.calendar_hint = false; }));
		return {};
	});
}

void append_poll_fds(vector<pollfd>& out) {
	if(worker.get_fd() != -1)
		out.push_back({.fd = worker.get_fd(), .events = POLLIN, .revents = 0});
	if(http) {
		const auto fds{http->get_poll_fds()};
		out.insert(out.end(), fds.begin(), fds.end());
	}
}

optional<steady_clock::time_point> get_next_deadline() {
	return http ? http->get_deadline() : nullopt;
}

void process(span<const pollfd> ready) {
	if(ranges::any_of(ready, [](const pollfd& p) { return p.fd == worker.get_fd() && p.revents != 0; }))
		worker.process();
	if(!http)
		return;
	auto responses{http->process(ready, steady_clock::now())};
	if(!responses) {
		http.reset();
		for(Source& s : sources)
			if(s.request_ != 0)
				finish(s, Feed::Result::Failed);
		return;
	}
	for(auto& response : *responses) {
		Source* const source{find_source(response.id_)};
		if(!source)
			continue;
		if(const Feed::Result result{Feed::judge(response)}; result == Feed::Result::Ok)
			read(*source, std::move(response));
		else
			finish(*source, result);
	}
	// curl and its connection hold about a megabyte; nobody needs them for the next half hour.
	if(http && !http->is_busy())
		http.reset();
}

}
