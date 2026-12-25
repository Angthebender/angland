#include "backend/calendar/own.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <format>
#include <memory>
#include <optional>
#include <utility>

#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>

#include "config/config.hpp"

using namespace std;
using namespace std::chrono;

namespace Own::File {

struct Record {
	uint64_t id{};
	string   title{};
	string   start{};   // "2026-12-25T13:00", or only the day
	int      minutes{}; // 0 for an all-day event
	string   repeats{};
};

struct Root {
	vector<Record> events{};
};

}

namespace {

using Own::Repeats;

constexpr array<string_view, Own::k_repeats_count> k_names{"never", "daily", "weekly", "monthly", "yearly"};
constexpr minutes                                  k_day{24h};
constexpr minutes                                  k_usual{1h};

optional<int> read_number(string_view text) {
	int        value{};
	const auto [end, error]{from_chars(text.data(), text.data() + text.size(), value)};
	return error == errc{} && end == text.data() + text.size() ? optional{value} : nullopt;
}

optional<Own::Event> from_record(const Own::File::Record& record) {
	const string_view start{record.start};
	const bool        is_all_day{start.size() == 10};
	if((!is_all_day && start.size() != 16) || start[4] != '-' || start[7] != '-')
		return nullopt;
	const auto y{read_number(start.substr(0, 4))}, m{read_number(start.substr(5, 2))}, d{read_number(start.substr(8, 2))};
	if(!y || !m || !d || *m < 1 || *d < 1)
		return nullopt;
	const year_month_day date{year{*y} / static_cast<unsigned>(*m) / static_cast<unsigned>(*d)};
	const auto           repeats{ranges::find(k_names, record.repeats.empty() ? k_names[0] : string_view{record.repeats})};
	if(!date.ok() || repeats == k_names.end())
		return nullopt;
	Own::Event out{.id_ = record.id,
		.title_         = Ics::clean_line(record.title, Own::k_max_title),
		.start_         = local_days{date},
		.is_all_day_    = is_all_day,
		.repeats_       = static_cast<Repeats>(repeats - k_names.begin())};
	if(is_all_day)
		return out;
	const auto hour{read_number(start.substr(11, 2))}, minute{read_number(start.substr(14, 2))};
	if(start[10] != 'T' || start[13] != ':' || !hour || !minute || *hour < 0 || *hour > 23 || *minute < 0 || *minute > 59 ||
		record.minutes < 1 || record.minutes > k_day.count())
		return nullopt;
	out.start_ += hours{*hour} + minutes{*minute};
	out.duration_ = minutes{record.minutes};
	return out;
}

// ---- Times in a line --------------------------------------------------------

enum class Half : uint8_t {
	None,
	Am,
	Pm,
};

/// @brief A time as it was written.
struct Clock {
	int    hour_{};
	int    minute_{};
	Half   half_{};
	bool   has_minutes_{};
	size_t end_{};
};

bool is_word(char c) {
	return isalnum(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) >= 0x80;
}

char to_lower(char c) {
	return static_cast<char>(tolower(static_cast<unsigned char>(c)));
}

optional<Clock> read_clock(string_view line, size_t at) {
	const auto count_digits{[&](size_t from) {
		size_t n{};
		while(from + n < line.size() && isdigit(static_cast<unsigned char>(line[from + n])))
			++n;
		return n;
	}};
	const size_t digits{count_digits(at)};
	if(digits < 1 || digits > 2)
		return nullopt;
	Clock out{.hour_ = *read_number(line.substr(at, digits)), .end_ = at + digits};
	if(out.end_ < line.size() && line[out.end_] == ':') {
		if(count_digits(out.end_ + 1) != 2)
			return nullopt;
		out.minute_      = *read_number(line.substr(out.end_ + 1, 2));
		out.has_minutes_ = true;
		out.end_ += 3;
	}
	const size_t half{out.end_ < line.size() && line[out.end_] == ' ' ? out.end_ + 1 : out.end_};
	if(half + 1 < line.size() && to_lower(line[half + 1]) == 'm' && (half + 2 == line.size() || !is_word(line[half + 2]))) {
		if(const char c{to_lower(line[half])}; c == 'a' || c == 'p') {
			out.half_ = c == 'a' ? Half::Am : Half::Pm;
			out.end_  = half + 2;
		}
	}
	if(out.minute_ > 59 || out.hour_ > (out.half_ == Half::None ? 23 : 12) || (out.half_ != Half::None && out.hour_ == 0))
		return nullopt;
	if(line.substr(out.end_).starts_with("–"))
		return out;
	if(out.end_ < line.size() && (is_word(line[out.end_]) || line[out.end_] == ':' || line[out.end_] == '/'))
		return nullopt; // "3D", "1:30:20" and "12/24" are no times
	return out;
}

/// @brief Returns where the second time of "1pm - 2pm" or "1pm to 2pm" begins.
optional<size_t> skip_to(string_view line, size_t at) {
	const auto skip_spaces{[&] {
		while(at < line.size() && line[at] == ' ')
			++at;
	}};
	skip_spaces();
	for(const string_view word : {"-", "–", "to ", "until ", "till "})
		if(line.substr(at).starts_with(word)) {
			at += word.size();
			skip_spaces();
			return at;
		}
	return nullopt;
}

minutes resolve(const Clock& clock, Half half) {
	if(half == Half::None)
		return hours{clock.hour_} + minutes{clock.minute_};
	return hours{clock.hour_ % 12 + (half == Half::Pm ? 12 : 0)} + minutes{clock.minute_};
}

struct Span {
	size_t  begin_{};
	size_t  end_{};
	minutes start_{};
	minutes duration_{k_usual};
};

optional<Span> read_span(string_view line, size_t at, bool is_24h) {
	const auto first{read_clock(line, at)};
	if(!first)
		return nullopt;
	optional<Clock> second{};
	if(const auto next{skip_to(line, first->end_)})
		second = read_clock(line, *next);
	const auto is_clear{[](const Clock& c) { return c.has_minutes_ || c.half_ != Half::None; }};
	if(second && !is_clear(*first) && !is_clear(*second))
		second.reset();
	if(!second && !is_clear(*first))
		return nullopt; // "Room 101" and "Chapter 5"
	const auto guess{[&](const Clock& c) {
		return c.half_ != Half::None ? c.half_ : !is_24h && c.hour_ >= 1 && c.hour_ <= 7 ? Half::Pm : Half::None;
	}};
	if(!second)
		return Span{.begin_ = at, .end_ = first->end_, .start_ = resolve(*first, guess(*first))};
	Half a{guess(*first)}, b{guess(*second)};
	// "1-2pm" is one afternoon, "11-1pm" begins before noon, and "10pm-1" ends after midnight.
	const auto other{[](Half h) { return h == Half::Am ? Half::Pm : Half::Am; }};
	if(first->half_ == Half::None && second->half_ != Half::None && first->hour_ <= 12) {
		a = second->half_;
		if(resolve(*first, a) >= resolve(*second, b))
			a = other(a);
	} else if(second->half_ == Half::None && first->half_ != Half::None && second->hour_ <= 12) {
		b = first->half_;
		if(resolve(*second, b) <= resolve(*first, a))
			b = other(b);
	}
	const minutes start{resolve(*first, a)};
	minutes       duration{resolve(*second, b) - start};
	if(duration <= 0min)
		duration += k_day;
	return Span{.begin_ = at, .end_ = second->end_, .start_ = start, .duration_ = duration};
}

string format_clock(minutes at, bool is_24h) {
	at %= k_day;
	const auto hour{at / 1h};
	const auto minute{(at % 1h).count()};
	if(is_24h)
		return format("{:02}:{:02}", hour, minute);
	const auto twelve{hour % 12 == 0 ? 12 : hour % 12};
	const auto half{hour < 12 ? "am" : "pm"};
	return minute == 0 ? format("{}{}", twelve, half) : format("{}:{:02}{}", twelve, minute, half);
}

}

namespace Own {

filesystem::path get_path() {
	return Config::get_path().parent_path() / k_file_name;
}

expected<vector<Event>, PrivateFile::Error> load() {
	const auto text{PrivateFile::read(get_path())};
	if(!text)
		return unexpected(text.error());
	if(!*text || (*text)->find_first_not_of(" \t\r\n") == string::npos)
		return {};
	File::Root root{};
	if(glz::read<glz::opts{.error_on_unknown_keys = false}>(root, **text))
		return unexpected(PrivateFile::Error::Broken);
	vector<Event> out{};
	for(const File::Record& record : root.events) {
		auto event{from_record(record)};
		if(!event)
			return unexpected(PrivateFile::Error::Broken);
		out.push_back(std::move(*event));
	}
	// Written by hand without a number, or copied with one that is taken.
	uint64_t next{1};
	for(const Event& e : out)
		next = max(next, e.id_ + 1);
	for(size_t i{}; i < out.size(); ++i)
		if(out[i].id_ == 0 || ranges::contains(out.begin(), out.begin() + static_cast<ptrdiff_t>(i), out[i].id_, &Event::id_))
			out[i].id_ = next++;
	return out;
}

bool save(span<const Event> events) {
	File::Root root{};
	for(const Event& e : events)
		root.events.push_back({.id = e.id_,
			.title                 = e.title_,
			.start                 = e.is_all_day_ ? format("{:%F}", e.start_) : format("{:%FT%H:%M}", floor<minutes>(e.start_)),
			.minutes               = static_cast<int>(e.duration_.count()),
			.repeats               = string{k_names[to_underlying(e.repeats_)]}});
	string out{};
	return !glz::write<glz::opts{.prettify = true}>(root, out) && PrivateFile::replace(get_path(), out);
}

Event read_line(string_view line, local_days day, bool is_24h) {
	optional<Span> found{};
	for(size_t i{}; i < line.size(); ++i)
		if(i == 0 || line[i - 1] == ' ' || line[i - 1] == '(')
			if(const auto span{read_span(line, i, is_24h)}) {
				found = span;
				i     = span->end_ - 1;
			}
	Event out{.start_ = day, .is_all_day_ = !found};
	if(!found) {
		out.title_ = Ics::clean_line(line, k_max_title);
		return out;
	}
	out.start_ += found->start_;
	out.duration_ = found->duration_;
	string before{line.substr(0, found->begin_)};
	while(before.ends_with(' '))
		before.pop_back();
	for(const string_view word : {"at", "from", "@"})
		if(before.size() >= word.size() && ranges::equal(string_view{before}.substr(before.size() - word.size()), word, {}, to_lower) &&
			(before.size() == word.size() || before[before.size() - word.size() - 1] == ' ')) {
			before.resize(before.size() - word.size());
			break;
		}
	out.title_ = Ics::clean_line(format("{} {}", before, line.substr(found->end_)), k_max_title);
	return out;
}

string write_line(const Event& event, bool is_24h) {
	if(event.is_all_day_)
		return event.title_;
	const minutes start{floor<minutes>(event.start_ - floor<days>(event.start_))};
	return format("{}{}{}-{}",
		event.title_,
		event.title_.empty() ? "" : " ",
		format_clock(start, is_24h),
		format_clock(start + event.duration_, is_24h));
}

Ics::Calendar to_calendar(span<const Event> events) {
	Ics::Calendar out{};
	for(const Event& e : events) {
		Ics::Event event{};
		event.title_       = e.title_;
		event.link_        = Ics::find_meeting_link(e.title_);
		event.start_       = e.start_;
		event.duration_    = e.is_all_day_ ? seconds{days{1}} : seconds{e.duration_};
		event.is_all_day_  = e.is_all_day_;
		event.is_floating_ = true;
		if(e.repeats_ != Repeats::Never) {
			event.repeat_        = make_unique<Ics::Repeat>();
			event.repeat_->rule_ = Recurrence::Rule{
				.frequency_ = static_cast<Recurrence::Frequency>(to_underlying(e.repeats_) - 1)};
		}
		out.events_.push_back(std::move(event));
	}
	return out;
}

}
