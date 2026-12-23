#include <algorithm>
#include <chrono>
#include <format>
#include <print>
#include <random>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

#include "backend/calendar/ics.hpp"

using namespace std;
using namespace std::chrono;

// Every calendar in here is invented.
namespace {

int failures{};

void check(bool is_true, string_view what, source_location at = source_location::current()) {
	if(is_true)
		return;
	++failures;
	println(stderr, "{}:{}: {}", at.file_name(), at.line(), what);
}

void check_equal(const string& got, string_view wanted, source_location at = source_location::current()) {
	if(got == wanted)
		return;
	++failures;
	println(stderr, "{}:{}:\n  got    {}\n  wanted {}", at.file_name(), at.line(), got, wanted);
}

#define CHECK(...) check((__VA_ARGS__), #__VA_ARGS__)

const time_zone& new_york() {
	return *locate_zone("America/New_York");
}

string wrap(string_view body) {
	return format("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nX-WR-CALNAME:Test\r\n{}END:VCALENDAR\r\n", body);
}

string event(string_view lines) {
	return format("BEGIN:VEVENT\r\nUID:one\r\nSUMMARY:Event\r\n{}END:VEVENT\r\n", lines);
}

Ics::Calendar read(string_view body) {
	auto calendar{Ics::parse(wrap(body))};
	CHECK(calendar.has_value());
	return calendar ? std::move(*calendar) : Ics::Calendar{};
}

/// @brief Lists starts as "MM-DD HH:MM", sorted.
string list(const Ics::Calendar& calendar, local_days from, local_days to, const time_zone& reader = new_york()) {
	auto found{Ics::expand(calendar, from, to, reader)};
	ranges::sort(found, {}, &Ics::Occurrence::start_);
	string out{};
	for(const auto& o : found)
		out += format("{}{}",
			out.empty() ? "" : ", ",
			calendar.events_[o.event_].is_all_day_ ? format("{:%m-%d}", o.start_)
												   : format("{:%m-%d %H:%M}", floor<minutes>(o.start_)));
	return out;
}

string repeat(string_view rule, string_view start, local_days from, local_days to, string_view more = {}) {
	return list(read(event(format("DTSTART;TZID=America/New_York:{}\r\nRRULE:{}\r\n{}", start, rule, more))), from, to);
}

/// @brief Only the days, for rules at 9 o'clock.
string days_of(string_view rule, string_view day, local_days from, local_days to) {
	const auto calendar{read(event(format("DTSTART;VALUE=DATE:{}\r\nRRULE:{}\r\n", day, rule)))};
	auto       found{Ics::expand(calendar, from, to, new_york())};
	ranges::sort(found, {}, &Ics::Occurrence::start_);
	string out{};
	for(const auto& o : found)
		out += format("{}{:%F}", out.empty() ? "" : " ", o.first_day_);
	return out;
}

constexpr local_days day(int y, unsigned m, unsigned d) {
	return local_days{year{y} / month{m} / chrono::day{d}};
}

// The examples of RFC 5545, section 3.8.5.3, with their results.
void test_rules() {
	const auto from{day(1997, 9, 1)};
	const auto to{day(1998, 12, 31)};
	check_equal(days_of("FREQ=DAILY;COUNT=10", "19970902", from, to),
		"1997-09-02 1997-09-03 1997-09-04 1997-09-05 1997-09-06 1997-09-07 1997-09-08 1997-09-09 1997-09-10 "
		"1997-09-11");
	check_equal(days_of("FREQ=DAILY;UNTIL=19970904", "19970902", from, to), "1997-09-02 1997-09-03 1997-09-04");
	check_equal(days_of("FREQ=DAILY;INTERVAL=10;COUNT=5", "19970902", from, to),
		"1997-09-02 1997-09-12 1997-09-22 1997-10-02 1997-10-12");
	check_equal(days_of("FREQ=WEEKLY;INTERVAL=2;WKST=SU", "19970902", from, day(1997, 10, 20)),
		"1997-09-02 1997-09-16 1997-09-30 1997-10-14");
	check_equal(days_of("FREQ=WEEKLY;COUNT=10;WKST=SU;BYDAY=TU,TH", "19970902", from, to),
		"1997-09-02 1997-09-04 1997-09-09 1997-09-11 1997-09-16 1997-09-18 1997-09-23 1997-09-25 1997-09-30 "
		"1997-10-02");
	check_equal(days_of("FREQ=WEEKLY;INTERVAL=2;COUNT=8;WKST=SU;BYDAY=TU,TH", "19970902", from, to),
		"1997-09-02 1997-09-04 1997-09-16 1997-09-18 1997-09-30 1997-10-02 1997-10-14 1997-10-16");
	check_equal(days_of("FREQ=WEEKLY;INTERVAL=2;COUNT=4;BYDAY=TU,SU;WKST=MO", "19970805", day(1997, 8, 1), to),
		"1997-08-05 1997-08-10 1997-08-19 1997-08-24");
	check_equal(days_of("FREQ=WEEKLY;INTERVAL=2;COUNT=4;BYDAY=TU,SU;WKST=SU", "19970805", day(1997, 8, 1), to),
		"1997-08-05 1997-08-17 1997-08-19 1997-08-31");
	check_equal(days_of("FREQ=MONTHLY;COUNT=4;BYDAY=1FR", "19970905", from, to),
		"1997-09-05 1997-10-03 1997-11-07 1997-12-05");
	check_equal(days_of("FREQ=MONTHLY;INTERVAL=2;COUNT=10;BYDAY=1SU,-1SU", "19970907", from, to),
		"1997-09-07 1997-09-28 1997-11-02 1997-11-30 1998-01-04 1998-01-25 1998-03-01 1998-03-29 1998-05-03 "
		"1998-05-31");
	check_equal(days_of("FREQ=MONTHLY;COUNT=6;BYDAY=-2MO", "19970922", from, to),
		"1997-09-22 1997-10-20 1997-11-17 1997-12-22 1998-01-19 1998-02-16");
	check_equal(days_of("FREQ=MONTHLY;BYMONTHDAY=-3", "19970928", from, day(1998, 2, 28)),
		"1997-09-28 1997-10-29 1997-11-28 1997-12-29 1998-01-29 1998-02-26");
	check_equal(days_of("FREQ=MONTHLY;COUNT=6;BYMONTHDAY=2,15", "19970902", from, to),
		"1997-09-02 1997-09-15 1997-10-02 1997-10-15 1997-11-02 1997-11-15");
	check_equal(days_of("FREQ=MONTHLY;COUNT=4;BYMONTHDAY=1,-1", "19970930", from, to),
		"1997-09-30 1997-10-01 1997-10-31 1997-11-01");
	check_equal(days_of("FREQ=MONTHLY;INTERVAL=2;BYDAY=TU", "19970902", from, day(1997, 11, 11)),
		"1997-09-02 1997-09-09 1997-09-16 1997-09-23 1997-09-30 1997-11-04 1997-11-11");
	check_equal(days_of("FREQ=YEARLY;COUNT=4;BYMONTH=6,7", "19970610", day(1997, 1, 1), to),
		"1997-06-10 1997-07-10 1998-06-10 1998-07-10");
	check_equal(days_of("FREQ=YEARLY;BYDAY=20MO", "19970519", day(1997, 1, 1), day(1999, 12, 31)),
		"1997-05-19 1998-05-18 1999-05-17");
	check_equal(days_of("FREQ=YEARLY;BYMONTH=3;BYDAY=TH", "19970313", day(1997, 1, 1), day(1998, 3, 10)),
		"1997-03-13 1997-03-20 1997-03-27 1998-03-05");
	check_equal(days_of("FREQ=MONTHLY;BYDAY=FR;BYMONTHDAY=13", "19980213", day(1998, 1, 1), day(2000, 12, 31)),
		"1998-02-13 1998-03-13 1998-11-13 1999-08-13 2000-10-13");
	check_equal(days_of("FREQ=YEARLY;INTERVAL=4;BYMONTH=11;BYDAY=TU;BYMONTHDAY=2,3,4,5,6,7,8",
					"19961105",
					day(1996, 1, 1),
					day(2004, 12, 31)),
		"1996-11-05 2000-11-07 2004-11-02");
	check_equal(days_of("FREQ=MONTHLY;COUNT=3;BYDAY=TU,WE,TH;BYSETPOS=3", "19970904", from, to),
		"1997-09-04 1997-10-07 1997-11-06");
	check_equal(days_of("FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-2", "19970929", from, day(1998, 3, 31)),
		"1997-09-29 1997-10-30 1997-11-27 1997-12-30 1998-01-29 1998-02-26 1998-03-30");
	check_equal(days_of("FREQ=MONTHLY;BYMONTHDAY=15,30;COUNT=5", "20070115", day(2007, 1, 1), day(2008, 1, 1)),
		"2007-01-15 2007-01-30 2007-02-15 2007-03-15 2007-03-30");
	// The 31st and February 29th only where they exist.
	check_equal(days_of("FREQ=MONTHLY", "20260131", day(2026, 1, 1), day(2026, 8, 31)),
		"2026-01-31 2026-03-31 2026-05-31 2026-07-31 2026-08-31");
	check_equal(days_of("FREQ=YEARLY", "20240229", day(2024, 1, 1), day(2032, 12, 31)),
		"2024-02-29 2028-02-29 2032-02-29");
	check_equal(days_of("FREQ=DAILY;BYMONTH=1;BYDAY=SA,SU", "20250101", day(2026, 1, 1), day(2026, 2, 28)),
		"2026-01-03 2026-01-04 2026-01-10 2026-01-11 2026-01-17 2026-01-18 2026-01-24 2026-01-25 2026-01-31");
	// A birthday from long ago, and a rule that has ended.
	check_equal(days_of("FREQ=YEARLY", "19500607", day(2026, 6, 1), day(2026, 6, 30)), "2026-06-07");
	check_equal(days_of("FREQ=DAILY;COUNT=400", "20250101", day(2026, 2, 1), day(2026, 2, 28)),
		"2026-02-01 2026-02-02 2026-02-03 2026-02-04");
	check_equal(days_of("FREQ=WEEKLY;UNTIL=20260105", "20250106", day(2026, 1, 1), day(2026, 2, 28)), "2026-01-05");
	// Lower case is fine; parts we do not know leave only the first date.
	check_equal(days_of("freq=daily;count=2", "20260105", day(2026, 1, 1), day(2026, 1, 31)), "2026-01-05 2026-01-06");
	for(const string_view rule : {"FREQ=HOURLY",
			"FREQ=YEARLY;BYWEEKNO=20",
			"FREQ=DAILY;INTERVAL=0",
			"FREQ=DAILY;COUNT=0",
			"INTERVAL=2",
			"FREQ=WEEKLY;BYDAY=XX",
			"FREQ=MONTHLY;BYMONTHDAY=32",
			"FREQ=MONTHLY;BYMONTHDAY=0",
			"FREQ=DAILY;UNTIL=never",
			"FREQ=",
			";;;",
			"=",
			"FREQ=DAILY;COUNT=99999999999999999999999"})
		check_equal(days_of(rule, "20260105", day(2026, 1, 1), day(2026, 3, 31)), "2026-01-05");
}

void test_clock_changes() {
	// 9:00 stays 9:00 over both changes (March 8th and November 1st, 2026, in New York).
	check_equal(repeat("FREQ=DAILY", "20260307T090000", day(2026, 3, 7), day(2026, 3, 9)),
		"03-07 09:00, 03-08 09:00, 03-09 09:00");
	check_equal(repeat("FREQ=WEEKLY", "20261025T090000", day(2026, 10, 25), day(2026, 11, 8)),
		"10-25 09:00, 11-01 09:00, 11-08 09:00");
	// 2:30 does not exist on March 8th: it moves by the hour that is missing. 1:30 on November 1st happens once here.
	check_equal(repeat("FREQ=DAILY", "20260307T023000", day(2026, 3, 7), day(2026, 3, 9)),
		"03-07 02:30, 03-08 03:30, 03-09 02:30");
	check_equal(repeat("FREQ=DAILY", "20261031T013000", day(2026, 10, 31), day(2026, 11, 2)),
		"10-31 01:30, 11-01 01:30, 11-02 01:30");
	// A series in Berlin seen from New York shifts by an hour while only one of them has changed.
	const auto berlin{
		read(event("DTSTART;TZID=Europe/Berlin:20260301T150000\r\nDURATION:PT1H\r\nRRULE:FREQ=WEEKLY\r\n"))};
	check_equal(list(berlin, day(2026, 3, 1), day(2026, 3, 31)),
		"03-01 09:00, 03-08 10:00, 03-15 10:00, 03-22 10:00, 03-29 09:00");
	// UNTIL in UTC: 9:00 in New York on the 5th is 14:00 UTC.
	check_equal(repeat("FREQ=DAILY;UNTIL=20260105T140000Z", "20260103T090000", day(2026, 1, 1), day(2026, 1, 9)),
		"01-03 09:00, 01-04 09:00, 01-05 09:00");
	check_equal(repeat("FREQ=DAILY;UNTIL=20260105T135959Z", "20260103T090000", day(2026, 1, 1), day(2026, 1, 9)),
		"01-03 09:00, 01-04 09:00");
}

void test_zones() {
	const auto at{[](string_view zone, string_view more = {}) {
		return list(read(format("{}{}", more, event(format("DTSTART;TZID={}:20260710T120000\r\n", zone)))),
			day(2026, 7, 1),
			day(2026, 7, 31));
	}};
	check_equal(at("Europe/London"), "07-10 07:00");
	check_equal(at("\"Europe/London\""), "07-10 07:00");
	check_equal(at("/citadel.org/20250101_1/Europe/London"), "07-10 07:00");
	check_equal(at("/x/America/Argentina/Buenos_Aires"), "07-10 11:00");
	check_equal(at("Pacific Standard Time"), "07-10 15:00");
	check_equal(at("W. Europe Standard Time"), "07-10 06:00");
	check_equal(at("India Standard Time"), "07-10 02:30");
	// Unknown and not described: the reader's own time.
	check_equal(at("Mars/Olympus Mons"), "07-10 12:00");
	check_equal(at("../../../etc/passwd"), "07-10 12:00");
	// Unknown, but described: Berlin's rules under an invented name.
	constexpr string_view k_zone{"BEGIN:VTIMEZONE\r\nTZID:Customized Time Zone\r\n"
								 "BEGIN:STANDARD\r\nDTSTART:16010101T030000\r\nTZOFFSETFROM:+0200\r\nTZOFFSETTO:+"
								 "0100\r\nRRULE:FREQ=YEARLY;BYDAY=-1SU;BYMONTH=10\r\nEND:STANDARD\r\n"
								 "BEGIN:DAYLIGHT\r\nDTSTART:16010101T020000\r\nTZOFFSETFROM:+0100\r\nTZOFFSETTO:+"
								 "0200\r\nRRULE:FREQ=YEARLY;BYDAY=-1SU;BYMONTH=3\r\nEND:DAYLIGHT\r\n"
								 "END:VTIMEZONE\r\n"};
	check_equal(at("Customized Time Zone", k_zone), "07-10 06:00");
	const auto winter{read(
		format("{}{}", event("DTSTART;TZID=Customized Time Zone:20260110T120000\r\n"), k_zone))}; // described after use
	check_equal(list(winter, day(2026, 1, 1), day(2026, 1, 31)), "01-10 06:00");
	const auto named{format("BEGIN:VTIMEZONE\r\nTZID:Home\r\nX-LIC-LOCATION:Asia/Tokyo\r\nEND:VTIMEZONE\r\n")};
	check_equal(at("Home", named), "07-09 23:00");

	const auto utc{read(event("DTSTART:20260710T033000Z\r\nDTEND:20260710T043000Z\r\n"))};
	check_equal(list(utc, day(2026, 7, 9), day(2026, 7, 9)), "07-09 23:30");
	const auto floating{read(event("DTSTART:20260710T080000\r\n"))};
	check_equal(list(floating, day(2026, 7, 10), day(2026, 7, 10)), "07-10 08:00");
	check_equal(list(floating, day(2026, 7, 10), day(2026, 7, 10), *locate_zone("Asia/Tokyo")), "07-10 08:00");
	for(const string_view name : {"Alaskan Standard Time",
			"FLE Standard Time",
			"GTB Standard Time",
			"Myanmar Standard Time",
			"Nepal Standard Time",
			"US Eastern Standard Time",
			"Argentina Standard Time",
			"UTC",
			"tzone://Microsoft/Utc",
			"Singapore Standard Time"})
		check(Zones::find(name) != nullptr, name);
}

void test_spans() {
	const auto span{[](string_view lines) {
		const auto calendar{read(event(lines))};
		const auto found{Ics::expand(calendar, day(2026, 1, 1), day(2026, 1, 31), new_york())};
		return found.size() == 1 ? format("{:%d}-{:%d} {}",
									   found[0].first_day_,
									   found[0].last_day_,
									   duration_cast<minutes>(found[0].end_ - found[0].start_).count())
								 : format("{} found", found.size());
	}};
	check_equal(span("DTSTART;VALUE=DATE:20260110\r\n"), "10-10 1440");
	check_equal(span("DTSTART;VALUE=DATE:20260110\r\nDTEND;VALUE=DATE:20260110\r\n"), "10-10 1440");
	check_equal(span("DTSTART;VALUE=DATE:20260110\r\nDTEND;VALUE=DATE:20260113\r\n"), "10-12 4320");
	check_equal(span("DTSTART;VALUE=DATE:20260110\r\nDURATION:P2D\r\n"), "10-11 2880");
	check_equal(span("DTSTART:20260110T220000\r\nDTEND:20260111T020000\r\n"), "10-11 240");
	check_equal(span("DTSTART:20260110T220000\r\nDTEND:20260111T000000\r\n"), "10-10 120");
	check_equal(span("DTSTART:20260110T220000\r\nDURATION:PT1H30M\r\n"), "10-10 90");
	check_equal(span("DTSTART:20260110T220000\r\n"), "10-10 0");
	check_equal(span("DTSTART:20260110T220000\r\nDTEND:20260109T220000\r\n"), "10-10 0");
	check_equal(span("DTSTART:20260110T220000\r\nDURATION:-PT1H\r\n"), "10-10 0");
	check_equal(
		span("DTSTART;TZID=America/New_York:20260110T220000\r\nDTEND;TZID=America/Los_Angeles:20260110T220000\r\n"),
		"10-11 180");
	// Began before the window.
	const auto trip{read(event("DTSTART;VALUE=DATE:20251220\r\nDTEND;VALUE=DATE:20260105\r\n"))};
	check_equal(list(trip, day(2026, 1, 1), day(2026, 1, 31)), "12-20");
	check_equal(list(trip, day(2026, 1, 5), day(2026, 1, 31)), "");
}

void test_exceptions() {
	constexpr string_view k_series{"DTSTART;TZID=America/New_York:20260105T090000\r\nDTEND;TZID=America/"
								   "New_York:20260105T100000\r\nRRULE:FREQ=DAILY;COUNT=5\r\n"};
	const auto            with{[&](string_view more, string_view others = {}) {
		return list(read(event(format("{}{}", k_series, more)) + string{others}), day(2026, 1, 1), day(2026, 1, 31));
	}};
	check_equal(with(""), "01-05 09:00, 01-06 09:00, 01-07 09:00, 01-08 09:00, 01-09 09:00");
	check_equal(with("EXDATE;TZID=America/New_York:20260106T090000,20260108T090000\r\n"),
		"01-05 09:00, 01-07 09:00, 01-09 09:00");
	check_equal(with("EXDATE:20260106T140000Z\r\nEXDATE;VALUE=DATE:20260107\r\n"),
		"01-05 09:00, 01-08 09:00, 01-09 09:00");
	check_equal(with("EXDATE:20260106T091500Z,broken,\r\n"),
		"01-05 09:00, 01-06 09:00, 01-07 09:00, 01-08 09:00, 01-09 09:00");
	check_equal(with("RDATE;TZID=America/New_York:20260120T110000,20260105T090000\r\n"),
		"01-05 09:00, 01-06 09:00, 01-07 09:00, 01-08 09:00, 01-09 09:00, 01-20 11:00");
	// Moved, called off, and a moved one whose series is missing.
	check_equal(with("",
					event("RECURRENCE-ID;TZID=America/New_York:20260106T090000\r\nDTSTART;TZID=America/"
						  "New_York:20260106T160000\r\n")),
		"01-05 09:00, 01-06 16:00, 01-07 09:00, 01-08 09:00, 01-09 09:00");
	check_equal(with("",
					event("RECURRENCE-ID:20260107T140000Z\r\nDTSTART;TZID=America/"
						  "New_York:20260107T090000\r\nSTATUS:CANCELLED\r\n")),
		"01-05 09:00, 01-06 09:00, 01-08 09:00, 01-09 09:00");
	check_equal(list(read(event("RECURRENCE-ID:20260107T140000Z\r\nDTSTART:20260107T150000Z\r\n")),
					day(2026, 1, 1),
					day(2026, 1, 31)),
		"01-07 10:00");
	// The changed one may stand before its series.
	const auto before{read(event("RECURRENCE-ID:20260106T140000Z\r\nDTSTART:20260106T210000Z\r\n") + event(k_series))};
	check_equal(list(before, day(2026, 1, 6), day(2026, 1, 6)), "01-06 16:00");
	check_equal(
		list(read(event("DTSTART:20260107T150000Z\r\nSTATUS:cancelled\r\n")), day(2026, 1, 1), day(2026, 1, 31)),
		"");
	const auto all_day{
		read(event("DTSTART;VALUE=DATE:20260105\r\nRRULE:FREQ=WEEKLY;COUNT=3\r\nEXDATE;VALUE=DATE:20260112\r\n") +
			event("RECURRENCE-ID;VALUE=DATE:20260119\r\nDTSTART;VALUE=DATE:20260121\r\n"))};
	check_equal(list(all_day, day(2026, 1, 1), day(2026, 1, 31)), "01-05, 01-21");
}

void test_text() {
	const auto one{[](string_view lines) {
		auto calendar{read(format("BEGIN:VEVENT\r\nDTSTART:20260110T080000\r\n{}END:VEVENT\r\n", lines))};
		return calendar.events_.size() == 1 ? std::move(calendar.events_[0]) : Ics::Event{};
	}};
	check_equal(one("SUMMARY:Lunch\\, then\\; more \\\\ \\n next\r\n").title_, "Lunch, then; more \\ next");
	check_equal(one("SUMMARY;LANGUAGE=en;X=\"a:b;c\":Quoted\r\n").title_, "Quoted");
	check_equal(one("summary:Folded li\r\n ne and a\r\n\tnother\r\n").title_, "Folded line and another");
	check_equal(one("SUMMARY:Gr\xC3\r\n \xBC\xC3\x9F"
					"e\r\n")
					.title_,
		"Grüße"); // folded inside a character
	check_equal(one("SUMMARY:\xFF\xFE"
					"bad\xC3(\xE2\x82\r\n")
					.title_,
		"\uFFFD\uFFFD"
		"bad\uFFFD(\uFFFD\uFFFD");
	check_equal(one("SUMMARY:\xC0\xAF\xED\xA0\x80\r\n").title_,
		"\uFFFD\uFFFD\uFFFD\uFFFD\uFFFD"); // overlong, surrogate
	check_equal(one("SUMMARY:a\x01\x1B[31mb\u202Egpj.exe\u200B\r\n").title_, "a[31mbgpj.exe\u200B");
	check_equal(one("SUMMARY:  \t many   spaces  \r\n").title_, "many spaces");
	CHECK(one(format("SUMMARY:{}\r\n", string(5000, 'x'))).title_.size() == 300);
	check_equal(one("LOCATION:https://meet.google.com/abc-defg-hij\r\n").location_, "Google Meet");
	check_equal(one("LOCATION:https://www.example.org/map?x=1\r\n").location_, "example.org");
	check_equal(one("LOCATION:Room 4\\, https://us02web.zoom.us/j/123\r\n").location_,
		"Room 4, https://us02web.zoom.us/j/123");

	const auto link{[&](string_view lines) { return one(lines).link_; }};
	check_equal(link("DESCRIPTION:Join: https://us02web.zoom.us/j/123?pwd=x.\\nBye\r\n"),
		"https://us02web.zoom.us/j/123?pwd=x");
	check_equal(link("DESCRIPTION:<a href=\"https://teams.microsoft.com/l/x?a=1&amp;b=2\">Join</a>\r\n"),
		"https://teams.microsoft.com/l/x?a=1&b=2");
	check_equal(link("DESCRIPTION:See https://example.org/agenda\r\n"), ""); // not a meeting, so nobody is sent there
	check_equal(
		link("DESCRIPTION:https://zoom.us.evil.example/j/1 https://notzoom.us/j/1 https://zoom.us@evil.example/\r\n"),
		"");
	check_equal(link("URL:https://example.org/party\r\n"), "https://example.org/party");
	check_equal(link("URL:https://example.org/party\r\nX-GOOGLE-CONFERENCE:https://meet.google.com/abc\r\n"),
		"https://meet.google.com/abc");
	for(const string_view bad : {"http://example.org",
			"javascript:alert(1)",
			"file:///etc/passwd",
			"https://",
			"https://a b",
			"https://a\"b",
			"https://user@host/",
			"https://$(id)/",
			"https://`id`/",
			"https://-x/",
			"https://host:99999999/",
			"https://h\xC3\xB6st/"})
		check_equal(link(format("URL:{}\r\n", bad)), "");
}

void test_broken() {
	CHECK(!Ics::parse(""));
	CHECK(!Ics::parse("<!DOCTYPE html><html><body>Sign in</body></html>"));
	CHECK(!Ics::parse(string(1'000'000, '\n')));
	CHECK(!Ics::parse("BEGIN:VEVENT\r\nDTSTART:20260101\r\nEND:VEVENT\r\n"));
	CHECK(Ics::parse("\xEF\xBB\xBF"
					 "BEGIN:VCALENDAR\nEND:VCALENDAR")
			.has_value());

	const auto count{[](string_view text) {
		const auto calendar{Ics::parse(text)};
		return calendar ? static_cast<int>(calendar->events_.size()) : -1;
	}};
	// Broken off, an END that is missing, one too many, none that fits.
	CHECK(count("BEGIN:VCALENDAR\nBEGIN:VEVENT\nDTSTART:20260101") == 1);
	CHECK(count("BEGIN:VCALENDAR\nBEGIN:VEVENT\nDTSTART:20260101\nBEGIN:VEVENT\nDTSTART:20260102\nEND:VEVENT\nEND:"
				"VCALENDAR") == 2);
	CHECK(count("BEGIN:VCALENDAR\nEND:VEVENT\nEND:X\nBEGIN:VEVENT\nDTSTART:20260101\nEND:VEVENT\nEND:VEVENT\nEND:"
				"VCALENDAR") == 1);
	// The alarm's text is not the event's, and an event without a usable start is nothing to show.
	const auto alarm{
		read(event("DTSTART:20260110T080000\r\nBEGIN:VALARM\r\nSUMMARY:Alarm\r\nDTSTART:20200101\r\nEND:VALARM\r\n"))};
	CHECK(alarm.events_.size() == 1 && alarm.events_[0].title_ == "Event" &&
		alarm.events_[0].start_ == day(2026, 1, 10) + 8h);
	for(const string_view start : {"",
			"DTSTART:\r\n",
			"DTSTART:20261301\r\n",
			"DTSTART:20260230\r\n",
			"DTSTART:2026-01-01\r\n",
			"DTSTART:20260101T250000\r\n",
			"DTSTART:99999999\r\n",
			"DTSTART:-0260101\r\n",
			"DTSTART:20260101T10\r\n",
			"DTSTART\r\n"})
		check(read(event(start)).events_.empty(), start);

	string deep{};
	for(int i{}; i < 10'000; ++i)
		deep += "BEGIN:X\r\n";
	CHECK(count(wrap(deep + event("DTSTART:20260101\r\n"))) == 0);

	// Bytes changed at random never do more than lose events.
	const string good{wrap("BEGIN:VTIMEZONE\r\nTZID:Z\r\nBEGIN:STANDARD\r\nDTSTART:19700101T000000\r\nTZOFFSETTO:+"
						   "0100\r\nRRULE:FREQ=YEARLY;BYDAY=-1SU;BYMONTH=10\r\nEND:STANDARD\r\nEND:VTIMEZONE\r\n" +
		event("DTSTART;TZID=Z:20260105T090000\r\nDTEND;TZID=Z:20260105T100000\r\nRRULE:FREQ=MONTHLY;BYDAY=1MO,-1FR;"
			  "BYSETPOS=1,-1\r\nEXDATE;TZID=Z:20260202T090000\r\nRDATE:20260115T090000Z\r\nLOCATION:https://"
			  "meet.google.com/a\r\nDESCRIPTION:a\\nb\r\n") +
		event("RECURRENCE-ID;TZID=Z:20260302T090000\r\nDTSTART;VALUE=DATE:20260303\r\nDURATION:P1D\r\n"))};
	mt19937      random{4};
	for(int i{}; i < 20'000; ++i) {
		string bad{good};
		for(int n{static_cast<int>(random() % 6)}; n >= 0; --n) {
			const size_t at{random() % bad.size()};
			switch(random() % 4) {
				case 0:
					bad[at] = static_cast<char>(random());
					break;
				case 1:
					bad.erase(at, random() % 20);
					break;
				case 2:
					bad.insert(at, bad.substr(random() % bad.size(), random() % 40));
					break;
				default:
					bad[at] = "0123456789:;,=-\r\nTZ"[random() % 19];
			}
		}
		if(const auto calendar{Ics::parse(bad)})
			static_cast<void>(Ics::expand(*calendar, day(2026, 1, 1), day(2026, 3, 31), new_york()));
	}
}

template<typename F>
milliseconds time_of(F&& run) {
	const auto begin{steady_clock::now()};
	run();
	return duration_cast<milliseconds>(steady_clock::now() - begin);
}

void test_huge() {
	string many{};
	for(int i{}; i < 30'000; ++i)
		many += event(format("DTSTART;TZID=America/New_York:2026{:02}{:02}T{:02}0000\r\nDURATION:PT1H\r\n",
			i % 12 + 1,
			i % 28 + 1,
			i % 24));
	Ics::Calendar big{};
	println("30000 events: parsed in {}", time_of([&] { big = read(many); }));
	CHECK(big.events_.size() == 20'000 && big.is_cut_);
	size_t found{};
	println("one month of them: {}",
		time_of([&] { found = Ics::expand(big, day(2026, 12, 1), day(2026, 12, 31), new_york()).size(); }));
	CHECK(found == 1666);

	// Rules made to run forever.
	string hostile{};
	string list_of_days{"-31"};
	for(int i{-30}; i < 31; ++i)
		if(i != 0)
			list_of_days += format(",{}", i);
	for(int i{}; i < 2000; ++i) {
		hostile += event("DTSTART:16010101T000000\r\nRRULE:FREQ=DAILY;COUNT=999999999999\r\n");
		hostile += event(
			format("DTSTART:16010101T000000\r\nRRULE:FREQ=YEARLY;COUNT=999999999999;BYMONTHDAY={}\r\n", list_of_days));
		hostile += event("DTSTART:20260101T000000\r\nRRULE:FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=30\r\n");
		hostile += event("DTSTART:20260101T000000\r\nRRULE:FREQ=YEARLY;INTERVAL=10000;COUNT=999999999999;BYMONTH=2;"
						 "BYMONTHDAY=30\r\n");
	}
	const auto bad{read(hostile)};
	const auto spent{
		time_of([&] { found = Ics::expand(bad, day(2026, 12, 1), day(2026, 12, 31), new_york()).size(); })};
	println("8000 hostile rules: {}, {} found", spent, found);
	CHECK(spent < 20s);

	stop_source stop{};
	stop.request_stop();
	CHECK(Ics::expand(bad, day(2026, 12, 1), day(2026, 12, 31), new_york(), stop.get_token()).empty());
	CHECK(Ics::parse(wrap(many), stop.get_token()).error() == Ics::ParseError::Cancelled);

	string line{"DTSTART:20260110T080000\r\nDESCRIPTION:"};
	for(int i{}; i < 200'000; ++i)
		line += string(70, 'x') + "\r\n ";
	line += "\r\n";
	println("one line of 14 MB: {}", time_of([&] { CHECK(read(event(line)).events_.size() == 1); }));
}

}

int main() {
	test_rules();
	test_clock_changes();
	test_zones();
	test_spans();
	test_exceptions();
	test_text();
	test_broken();
	test_huge();
	if(failures == 0)
		println("ok");
	return failures == 0 ? 0 : 1;
}
