#include "backend/calendar/recurrence.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <ranges>
#include <string>
#include <system_error>
#include <utility>

using namespace std;
using namespace std::chrono;

namespace {

using Recurrence::Budget;
using Recurrence::Frequency;
using Recurrence::Rule;
using Recurrence::WeekdayRule;

constexpr int    k_max_interval{10'000};
constexpr size_t k_max_list{400}; // more entries than a year has days say nothing new

template<typename T>
optional<T> to_number(string_view text) {
	if(text.starts_with('+'))
		text.remove_prefix(1);
	T value{};
	const auto [end, error]{from_chars(text.data(), text.data() + text.size(), value)};
	if(text.empty() || error != errc{} || end != text.data() + text.size())
		return nullopt;
	return value;
}

optional<weekday> to_weekday(string_view text) {
	constexpr array<string_view, 7> k_names{"SU", "MO", "TU", "WE", "TH", "FR", "SA"};
	const auto                      it{ranges::find(k_names, text)};
	if(it == k_names.end())
		return nullopt;
	return weekday{static_cast<unsigned>(it - k_names.begin())};
}

optional<WeekdayRule> to_weekday_rule(string_view text) {
	if(text.size() < 2)
		return nullopt;
	const auto day{to_weekday(text.substr(text.size() - 2))};
	const auto number{text.substr(0, text.size() - 2)};
	const auto nth{number.empty() ? optional<int>{0} : to_number<int>(number)};
	if(!day || !nth || *nth < -53 || *nth > 53 || (!number.empty() && *nth == 0))
		return nullopt;
	return WeekdayRule{.day_ = *day, .nth_ = *nth};
}

/// @brief Reads a comma list; false if any entry is wrong, so that a rule is never followed in half.
template<typename T, typename F>
bool read_list(string_view text, vector<T>& out, F&& to_value) {
	for(const auto part : text | views::split(',')) {
		const auto value{to_value(string_view{part})};
		if(!value || out.size() == k_max_list)
			return false;
		out.push_back(*value);
	}
	return !out.empty();
}

template<typename T>
auto in_range(T low, T high) {
	return [=](string_view text) -> optional<T> {
		const auto value{to_number<T>(text)};
		return value && *value >= low && *value <= high && *value != 0 ? value : nullopt;
	};
}

bool matches_month_day(const Rule& rule, year_month_day date) {
	if(rule.by_month_day_.empty())
		return true;
	const int day{static_cast<int>(static_cast<unsigned>(date.day()))};
	const int length{static_cast<int>(static_cast<unsigned>((date.year() / date.month() / last).day()))};
	return ranges::any_of(rule.by_month_day_, [&](int d) { return d > 0 ? d == day : length + 1 + d == day; });
}

bool matches_month(const Rule& rule, month m) {
	return rule.by_month_.empty() || ranges::contains(rule.by_month_, static_cast<unsigned>(m));
}

bool matches_weekday(const Rule& rule, weekday day) {
	return rule.by_day_.empty() || ranges::contains(rule.by_day_, day, &WeekdayRule::day_);
}

/// @brief Adds the days of [first, last] that BYDAY names, counting "the n-th" inside this span.
void add_weekdays(const Rule& rule, local_days first, local_days last, vector<local_days>& out) {
	for(const auto& [day, nth] : rule.by_day_) {
		if(nth >= 0) {
			const local_days begin{first + (day - weekday{first})};
			if(nth > 0) {
				if(const local_days date{begin + weeks{nth - 1}}; date <= last)
					out.push_back(date);
				continue;
			}
			for(local_days date{begin}; date <= last; date += weeks{1})
				out.push_back(date);
		} else if(const local_days date{last - (weekday{last} - day) + weeks{nth + 1}}; date >= first) {
			out.push_back(date);
		}
	}
}

void add_month(const Rule& rule, year_month month, day fallback, vector<local_days>& out) {
	const local_days first{month / 1};
	const local_days last{month / chrono::last};
	if(!rule.by_month_day_.empty()) {
		for(local_days date{first}; date <= last; date += days{1})
			if(matches_month_day(rule, year_month_day{date}) && matches_weekday(rule, weekday{date}))
				out.push_back(date);
	} else if(!rule.by_day_.empty()) {
		add_weekdays(rule, first, last, out);
	} else if(const year_month_day date{month / fallback}; date.ok()) {
		out.push_back(local_days{date}); // a month without a 31st is skipped, as the RFC wants
	}
}

void add_year(const Rule& rule, year y, year_month_day start, vector<local_days>& out) {
	if(rule.by_month_.empty() && rule.by_month_day_.empty() && !rule.by_day_.empty()) {
		add_weekdays(rule, local_days{y / January / 1}, local_days{y / December / 31}, out);
		return;
	}
	for(unsigned m{1}; m <= 12; ++m) {
		const bool is_wanted{rule.by_month_.empty() ? !rule.by_month_day_.empty() || month{m} == start.month()
													: ranges::contains(rule.by_month_, m)};
		if(is_wanted)
			add_month(rule, y / month{m}, start.day(), out);
	}
}

void keep_positions(const Rule& rule, vector<local_days>& dates) {
	ranges::sort(dates);
	dates.erase(ranges::unique(dates).begin(), dates.end());
	if(rule.by_position_.empty())
		return;
	vector<local_days> kept{};
	const int          size{static_cast<int>(dates.size())};
	for(const int position : rule.by_position_)
		if(const int at{position > 0 ? position - 1 : size + position}; at >= 0 && at < size)
			kept.push_back(dates[static_cast<size_t>(at)]);
	ranges::sort(kept);
	kept.erase(ranges::unique(kept).begin(), kept.end());
	dates = std::move(kept);
}

/// @brief One step of a rule: where it begins, and the dates in it.
struct Period {
	local_days         begin_{};
	vector<local_days> dates_{};
};

void fill(const Rule& rule, local_days start, int64_t index, Period& period) {
	const int64_t        step{index * rule.interval_};
	const year_month_day first{start};
	period.dates_.clear();
	switch(rule.frequency_) {
		case Frequency::Daily: {
			period.begin_ = start + days{step};
			const year_month_day date{period.begin_};
			if(matches_month(rule, date.month()) && matches_month_day(rule, date) &&
				matches_weekday(rule, weekday{period.begin_}))
				period.dates_.push_back(period.begin_);
			break;
		}
		case Frequency::Weekly:
			period.begin_ = start - (weekday{start} - rule.week_start_) + weeks{step};
			for(int i{}; i < 7; ++i) {
				const local_days date{period.begin_ + days{i}};
				const bool       is_wanted{
					rule.by_day_.empty() ? weekday{date} == weekday{start} : matches_weekday(rule, weekday{date})};
				if(is_wanted && matches_month(rule, year_month_day{date}.month()))
					period.dates_.push_back(date);
			}
			break;
		case Frequency::Monthly: {
			const year_month month{first.year() / first.month() + months{step}};
			period.begin_ = local_days{month / 1};
			if(matches_month(rule, month.month()))
				add_month(rule, month, first.day(), period.dates_);
			break;
		}
		case Frequency::Yearly: {
			const year y{first.year() + years{step}};
			period.begin_ = local_days{y / January / 1};
			add_year(rule, y, first, period.dates_);
			break;
		}
	}
	keep_positions(rule, period.dates_);
}

/// @brief Returns about how much work one period is, so that a budget limits time and not only dates.
size_t get_cost(const Rule& rule) {
	const size_t days_wanted{rule.by_month_day_.size()};
	const size_t weekdays{rule.by_day_.size()};
	switch(rule.frequency_) {
		case Frequency::Daily:
			return 1 + (days_wanted + weekdays) / 8;
		case Frequency::Weekly:
			return 2 + weekdays / 2;
		case Frequency::Monthly:
			return 1 + weekdays / 2 + days_wanted * 4;
		case Frequency::Yearly:
			return 4 + weekdays * 12 + days_wanted * 48;
	}
	return 1;
}

/// @brief Returns the last period that surely ends before `from`, so that a rule from years ago costs nothing.
int64_t find_first_period(const Rule& rule, local_days start, local_days from) {
	const int64_t gap{(from - start).count()};
	if(gap <= 0)
		return 0;
	const auto length{[&] -> int64_t {
		switch(rule.frequency_) {
			case Frequency::Daily:
				return 1;
			case Frequency::Weekly:
				return 7;
			case Frequency::Monthly:
				return 31;
			case Frequency::Yearly:
				return 366;
		}
		return 366;
	}()};
	return max<int64_t>(gap / (length * rule.interval_) - 1, 0);
}

}

namespace Recurrence {

optional<local_seconds> parse_time(string_view text) {
	const auto number{[&](size_t at, size_t size) {
		const string_view part{text.substr(at, size)};
		return ranges::all_of(part, [](char c) { return c >= '0' && c <= '9'; }) ? to_number<int>(part) : nullopt;
	}};
	if(text.size() != 8 && (text.size() != 15 || text[8] != 'T'))
		return nullopt;
	const auto y{number(0, 4)}, m{number(4, 2)}, d{number(6, 2)};
	if(!y || !m || !d)
		return nullopt;
	const year_month_day date{year{*y} / *m / *d};
	if(!date.ok() || *y < 1600 || *y > 2400)
		return nullopt;
	if(text.size() == 8)
		return local_days{date};
	const auto h{number(9, 2)}, min{number(11, 2)}, s{number(13, 2)};
	if(!h || !min || !s || *h > 23 || *min > 59 || *s > 60)
		return nullopt;
	return local_days{date} + hours{*h} + minutes{*min} + seconds{std::min(*s, 59)};
}

optional<Rule> parse(string_view text) {
	string upper{text.substr(0, 4096)};
	ranges::transform(upper, upper.begin(), [](char c) {
		return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
	});

	Rule rule{};
	bool has_frequency{};
	for(const auto range : upper | views::split(';')) {
		const string_view part{range};
		if(part.empty())
			continue;
		const auto equals{part.find('=')};
		if(equals == string_view::npos)
			return nullopt;
		const string_view name{part.substr(0, equals)};
		const string_view value{part.substr(equals + 1)};
		bool              is_good{true};
		if(name == "FREQ") {
			constexpr array<string_view, 4> k_names{"DAILY", "WEEKLY", "MONTHLY", "YEARLY"};
			const auto                      it{ranges::find(k_names, value)};
			is_good = has_frequency = it != k_names.end();
			rule.frequency_         = static_cast<Frequency>(it - k_names.begin());
		} else if(name == "INTERVAL") {
			const auto interval{in_range<int>(1, k_max_interval)(value)};
			is_good        = interval.has_value();
			rule.interval_ = interval.value_or(1);
		} else if(name == "COUNT") {
			rule.count_ = to_number<size_t>(value);
			is_good     = rule.count_ && *rule.count_ > 0;
		} else if(name == "UNTIL") {
			rule.is_until_utc_ = value.ends_with('Z');
			rule.until_        = parse_time(value.substr(0, value.size() - (rule.is_until_utc_ ? 1 : 0)));
			is_good            = rule.until_.has_value();
			if(is_good && value.size() == 8)
				*rule.until_ += days{1} - seconds{1}; // that whole day
		} else if(name == "BYDAY") {
			is_good = read_list(value, rule.by_day_, to_weekday_rule);
		} else if(name == "BYMONTHDAY") {
			is_good = read_list(value, rule.by_month_day_, in_range<int>(-31, 31));
		} else if(name == "BYMONTH") {
			is_good = read_list(value, rule.by_month_, in_range<unsigned>(1, 12));
		} else if(name == "BYSETPOS") {
			is_good = read_list(value, rule.by_position_, in_range<int>(-366, 366));
		} else if(name == "WKST") {
			const auto day{to_weekday(value)};
			is_good          = day.has_value();
			rule.week_start_ = day.value_or(Monday);
		} else {
			// BYHOUR, BYYEARDAY, BYWEEKNO and the like: showing wrong dates would be worse than showing one.
			is_good = name.starts_with("X-");
		}
		if(!is_good)
			return nullopt;
	}
	if(!has_frequency)
		return nullopt;
	return rule;
}

void walk(const Rule&                    rule,
	local_seconds                        start,
	local_days                           from,
	local_days                           to,
	Budget&                              budget,
	const function<bool(local_seconds)>& visit) {
	const local_days first{floor<days>(start)};
	const seconds    time{start - first};
	const auto is_over{[&](local_seconds date) { return rule.until_ && !rule.is_until_utc_ && date > *rule.until_; }};
	if(!budget.take() || !visit(start))
		return;

	const size_t cost{get_cost(rule)};
	size_t       seen{1};
	Period       period{};
	// With a COUNT every date before the window has to be counted.
	for(int64_t i{rule.count_ ? 0 : find_first_period(rule, first, from)};; ++i) {
		fill(rule, first, i, period);
		if(period.begin_ > to || !budget.take(cost + period.dates_.size()))
			return;
		for(const local_days day : period.dates_) {
			const local_seconds date{day + time};
			if(date <= start)
				continue;
			if(is_over(date) || (rule.count_ && seen >= *rule.count_))
				return;
			++seen;
			if(!visit(date))
				return;
		}
	}
}

}
