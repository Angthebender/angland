#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

#include <sys/stat.h>
#include <unistd.h>

#include "backend/calendar/own.hpp"

using namespace std;
using namespace std::chrono;

namespace {

int                  failures{};
constexpr local_days k_day{2026y / December / 25};

#define CHECK(x) \
	do { \
		if(!(x)) { \
			printf("line %d: %s\n", __LINE__, #x); \
			++failures; \
		} \
	} while(false)

string say(string_view line, bool is_24h = false) {
	const Own::Event e{Own::read_line(line, k_day, is_24h)};
	if(e.is_all_day_)
		return e.title_ + "|all";
	return format("{}|{:%H:%M}+{}", e.title_, floor<minutes>(e.start_), e.duration_.count());
}

void check(string_view line, string_view wanted, bool is_24h = false) {
	if(const string got{say(line, is_24h)}; got != wanted) {
		printf("\"%.*s\" gives %s, not %.*s\n", static_cast<int>(line.size()), line.data(), got.c_str(), static_cast<int>(wanted.size()), wanted.data());
		++failures;
	}
	// What the editor shows for the event has to be read as the same event again.
	const Own::Event event{Own::read_line(line, k_day, is_24h)};
	if(Own::read_line(Own::write_line(event, is_24h), k_day, is_24h) != event) {
		printf("\"%s\" does not come back\n", Own::write_line(event, is_24h).c_str());
		++failures;
	}
}

void check_lines() {
	check("Lunch 1pm", "Lunch|13:00+60");
	check("Lunch at 1pm with Mika", "Lunch with Mika|13:00+60");
	check("Lunch 1pm-2:30pm", "Lunch|13:00+90");
	check("Class 1-2pm", "Class|13:00+60");
	check("Class from 11-1pm", "Class|11:00+120");
	check("Party 10pm to 1am", "Party|22:00+180");
	check("Party 10pm - 1", "Party|22:00+180");
	check("8:30 am Dentist", "Dentist|08:30+60");
	check("Class 2:15–3:30", "Class|14:15+75");
	check("Class 14:15-15:30", "Class|14:15+75", true);
	check("Early 5:30", "Early|05:30+60", true);
	check("Midnight 12am", "Midnight|00:00+60");
	check("Noon 12pm", "Noon|12:00+60");
	check("Exam Room 101", "Exam Room 101|all");
	check("Chapter 5", "Chapter 5|all");
	check("Read 5-6", "Read 5-6|all");
	check("Holiday", "Holiday|all");
	check("See 3D film", "See 3D film|all");
	check("Due 12/24", "Due 12/24|all");
	check("Watch 24:00", "Watch 24:00|all", true);
	check("News 6pm show 8pm", "News 6pm show|20:00+60");
	check("7pm", "|19:00+60");
	check("Café à 7pm", "Café à|19:00+60");
	check("", "|all");
	check("13pm 25:00 1:75", "13pm 25:00 1:75|all");
}

void check_file() {
	const auto path{Own::get_path()};
	CHECK(Own::load() && Own::load()->empty());
	const vector<Own::Event> events{
		{.id_ = 1, .title_ = "Lunch \"at\" Mika’s", .start_ = k_day + 13h, .duration_ = 90min},
		{.id_ = 7, .title_ = "Holiday", .start_ = k_day, .is_all_day_ = true, .repeats_ = Own::Repeats::Yearly},
	};
	CHECK(Own::save(events));
	CHECK(Own::load() == events);
	struct stat info{};
	CHECK(stat(path.c_str(), &info) == 0 && (info.st_mode & 0777) == 0600);

	const auto write{[&](string_view text) { ofstream{path} << text; }};
	write(R"({"events":[{"title":"By hand","start":"2026-12-25"},{"id":3,"title":"x","start":"2026-12-25T09:00","minutes":30,"new":1}]})");
	const auto hand{Own::load()};
	CHECK(hand && hand->size() == 2 && (*hand)[0].id_ == 4 && (*hand)[1].duration_ == 30min);
	for(const string_view bad : {"{", R"({"events":[{"title":"a","start":"2026-02-30"}]})", R"({"events":[{"title":"a","start":"2026-12-25T09:00"}]})",
			R"({"events":[{"title":"a","start":"2026-12-25","repeats":"hourly"}]})", R"({"events":[{"title":"a","start":""}]})"}) {
		write(bad);
		CHECK(!Own::load());
	}
}

void check_calendar() {
	const vector<Own::Event> events{
		{.id_ = 1, .title_ = "Class", .start_ = local_days{2026y / December / 4} + 10h, .duration_ = 75min, .repeats_ = Own::Repeats::Weekly},
		{.id_ = 2, .title_ = "Call https://zoom.us/j/12345", .start_ = k_day + 23h, .duration_ = 2h},
		{.id_ = 3, .title_ = "Holiday", .start_ = k_day, .is_all_day_ = true},
	};
	const auto calendar{Own::to_calendar(events)};
	const auto all{Ics::expand(calendar, local_days{2026y / December / 1}, local_days{2026y / December / 31}, *current_zone())};
	CHECK(ranges::count(all, 0u, &Ics::Occurrence::event_) == 4); // 4, 11, 18, 25
	for(const auto& o : all) {
		if(o.event_ == 0)
			CHECK(o.end_ - o.start_ == 75min && o.start_ - o.first_day_ == 10h);
		if(o.event_ == 1)
			CHECK(o.first_day_ == k_day && o.last_day_ == k_day + days{1});
		if(o.event_ == 2)
			CHECK(o.first_day_ == k_day && o.last_day_ == k_day);
	}
	CHECK(!calendar.events_[1].link_.empty());
}

}

int main() {
	char folder[]{"/tmp/angland-own-XXXXXX"};
	if(!mkdtemp(folder))
		return 1;
	setenv("HOME", folder, 1);
	if(!Own::get_path().string().starts_with(folder)) {
		printf("the test would write to the events of the user\n");
		return 1;
	}
	check_lines();
	check_file();
	check_calendar();
	filesystem::remove_all(folder);
	printf(failures ? "own events: %d failed\n" : "own events: ok\n", failures);
	return failures != 0;
}
