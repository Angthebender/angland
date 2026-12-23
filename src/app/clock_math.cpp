#include "app/clock_math.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <format>
#include <system_error>

using namespace std;
using namespace std::chrono;

namespace ClockMath {

Duration Span::get_elapsed(const Duration now) const {
	return since_ ? banked_ + max(now - *since_, Duration::zero()) : banked_;
}

void Span::start(const Duration now) {
	if(!since_)
		since_ = now;
}

void Span::pause(const Duration now) {
	banked_ = get_elapsed(now);
	since_.reset();
}

seconds to_shown_left(const Duration left) {
	return ceil<seconds>(max(left, Duration::zero()));
}

Duration get_until_tick_down(const Duration left) {
	return left > Duration::zero() ? left - (to_shown_left(left) - 1s) : Duration::zero();
}

Duration get_until_tick_up(const Duration elapsed) {
	return floor<seconds>(elapsed) + 1s - elapsed;
}

string format_clock(const seconds time) {
	const int64_t total{max<int64_t>(time.count(), 0)};
	const int64_t h{total / 3600};
	const int64_t m{total / 60 % 60};
	const int64_t s{total % 60};
	return h > 0 ? format("{}:{:02}:{:02}", h, m, s) : format("{}:{:02}", m, s);
}

string format_short(const seconds time, const bool should_round_up) {
	if(time < 10min)
		return format_clock(time);
	const auto whole{should_round_up ? ceil<minutes>(time) : floor<minutes>(time)};
	if(whole < 100min)
		return format("{}m", whole.count());
	return format("{}h", (should_round_up ? ceil<hours>(time) : floor<hours>(time)).count());
}

string format_hundredths(const Duration time) {
	const Duration positive{max(time, Duration::zero())};
	const auto     whole{floor<seconds>(positive)};
	return format("{}.{:02}", format_clock(whole), (positive - whole) / 10ms);
}

string format_length(const seconds length) {
	const int64_t total{max<int64_t>(length.count(), 0)};
	string        text{};
	const auto    add = [&text](int64_t value, string_view unit) {
		if(value > 0)
			text += format("{}{} {}", text.empty() ? "" : " ", value, unit);
	};
	add(total / 3600, "h");
	add(total / 60 % 60, "min");
	add(total % 60, "s");
	return text.empty() ? "0 s" : text;
}

optional<seconds> parse_length(string_view text) {
	struct Unit {
		char    letter_{};
		seconds size_{};
	};
	constexpr Unit k_units[]{{'h', 1h}, {'m', 1min}, {'s', 1s}};

	const auto take_number = [&text]() -> optional<seconds::rep> {
		uint32_t value{};
		const auto [end, error]{from_chars(text.data(), text.data() + text.size(), value)};
		// The bound keeps every product below far away from an overflow.
		if(error != errc{} || value > k_longest.count())
			return nullopt;
		text.remove_prefix(static_cast<size_t>(end - text.data()));
		return value;
	};

	seconds     total{};
	const Unit* unit{begin(k_units)};
	bool        has_unit{};
	while(!text.empty()) {
		const auto value{take_number()};
		if(!value)
			return nullopt;
		if(text.empty()) {
			// Only a number on its own may go without a unit.
			if(has_unit)
				return nullopt;
			total = minutes{*value};
			break;
		}
		// From hours to seconds, each at most once.
		unit = find_if(unit, end(k_units), [letter = text.front()](const Unit& u) { return u.letter_ == letter; });
		if(unit == end(k_units))
			return nullopt;
		total    += *value * unit->size_;
		has_unit = true;
		++unit;
		text.remove_prefix(1);
	}
	if(total < 1s || total > k_longest)
		return nullopt;
	return total;
}

}
