#include <cstdlib>
#include <print>
#include <source_location>

#include "app/clock_math.hpp"

using namespace std;
using namespace std::chrono;
using namespace ClockMath;

namespace {

int failures{};

void check(bool is_ok, source_location where = source_location::current()) {
	if(is_ok)
		return;
	++failures;
	println(stderr, "{}:{}: failed", where.file_name(), where.line());
}

void test_parse() {
	check(parse_length("5m") == 5min);
	check(parse_length("1h30m") == 90min);
	check(parse_length("90s") == 90s);
	check(parse_length("10") == 10min);
	check(parse_length("1h5s") == 3605s);
	check(parse_length("1h2m3s") == 3723s);
	check(parse_length("24h") == 24h);
	check(parse_length("1440") == 24h);
	check(parse_length("86400s") == 24h);
	check(parse_length("0h5m") == 5min);
	for(const string_view bad : {"", " ", "0", "0m", "m", "h5", "5 m", " 5m", "5m ", "5M", "-5", "+5", "1.5h", "5m5", "1h30", "5m5m",
			"5s1h", "5x", "25h", "24h1s", "1441", "86401s", "4294967295h", "99999999999999999999", "5m\n", "5:00", "0x5"})
		check(!parse_length(bad));
	check(!parse_length(string_view{"5m\0", 3}));
}

void test_format() {
	check(format_clock(0s) == "0:00");
	check(format_clock(5s) == "0:05");
	check(format_clock(245s) == "4:05");
	check(format_clock(3599s) == "59:59");
	check(format_clock(3600s) == "1:00:00");
	check(format_clock(24h) == "24:00:00");
	check(format_clock(-5s) == "0:00");
	check(format_short(599s, true) == "9:59");
	check(format_short(600s, true) == "10m");
	check(format_short(601s, true) == "11m");
	check(format_short(601s, false) == "10m");
	check(format_short(99min, true) == "99m");
	check(format_short(99min + 1s, true) == "2h");
	check(format_short(119min, false) == "1h");
	check(format_short(24h, true) == "24h");
	check(format_hundredths(0ns) == "0:00.00");
	check(format_hundredths(9ms) == "0:00.00");
	check(format_hundredths(10ms) == "0:00.01");
	check(format_hundredths(999999999ns) == "0:00.99");
	check(format_hundredths(1h + 2min + 3s + 450ms) == "1:02:03.45");
	check(format_length(5min) == "5 min");
	check(format_length(90min) == "1 h 30 min");
	check(format_length(45s) == "45 s");
	check(format_length(3723s) == "1 h 2 min 3 s");
	check(format_length(24h) == "24 h");
	check(format_length(0s) == "0 s");
}

void test_ticks() {
	check(to_shown_left(5s) == 5s);
	check(to_shown_left(5s - 1ns) == 5s);
	check(to_shown_left(1ns) == 1s);
	check(to_shown_left(0ns) == 0s);
	check(to_shown_left(-3s) == 0s);
	check(get_until_tick_down(5s) == 1s);
	check(get_until_tick_down(4s + 200ms) == 200ms);
	check(get_until_tick_down(1ns) == 1ns);
	check(get_until_tick_down(0ns) == 0ns);
	check(get_until_tick_up(0ns) == 1s);
	check(get_until_tick_up(1s + 300ms) == 700ms);
}

void test_span() {
	Span span{};
	check(!span.is_running() && span.get_elapsed(9s) == 0s);
	span.start(10s);
	span.start(11s); // already runs
	check(span.is_running() && span.get_elapsed(13s) == 3s);
	check(span.get_elapsed(5s) == 0s); // never negative
	span.pause(14s);
	check(!span.is_running() && span.get_elapsed(100s) == 4s);
	span.pause(200s); // already paused
	check(span.get_elapsed(300s) == 4s);
	span.start(1000s);
	check(span.get_elapsed(1001s) == 5s);
}

}

int main() {
	test_parse();
	test_format();
	test_ticks();
	test_span();
	println("clock_math: {}", failures == 0 ? "ok" : "FAILED");
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
