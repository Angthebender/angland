#include "backend/calendar/status.hpp"

#include <cstdint>
#include <cstdio>
#include <format>
#include <string_view>

#include <fcntl.h>
#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>
#include <unistd.h>

#include "backend/ipc.hpp"

using namespace std;
using namespace std::chrono;

namespace Status {

/// @brief Entry as it is written.
struct Line {
	string  id{};
	string  result{};
	int64_t updated{}; // seconds since 1970, 0 for never
	bool    loading{};
};

string get_path() {
	const auto address{Ipc::Island::get_address()};
	if(!address)
		return {};
	string                path{address->sun_path};
	constexpr string_view k_end{".sock"};
	if(path.ends_with(k_end))
		path.resize(path.size() - k_end.size());
	return path + "-calendars.json";
}

void save(span<const Entry> entries) {
	const string path{get_path()};
	if(path.empty())
		return;
	vector<Line> lines{};
	for(const Entry& e : entries)
		lines.push_back({
			.id      = e.id_,
			.result  = string{Feed::to_string(e.result_)},
			.updated = e.updated_ ? floor<seconds>(*e.updated_).time_since_epoch().count() : 0,
			.loading = e.is_loading_,
		});
	string text{};
	if(glz::write_json(lines, text))
		return;
	const string temp{path + ".new"};
	const int    fd{open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600)};
	if(fd == -1)
		return;
	const bool is_written{write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size())};
	close(fd);
	if(!is_written || rename(temp.c_str(), path.c_str()) == -1)
		unlink(temp.c_str());
}

vector<Entry> load() {
	const int fd{open(get_path().c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC)};
	if(fd == -1)
		return {};
	string        text(size_t{16} * 1024, '\0');
	const ssize_t size{read(fd, text.data(), text.size())};
	close(fd);
	if(size <= 0)
		return {};
	text.resize(static_cast<size_t>(size));
	vector<Line> lines{};
	if(glz::read<glz::opts{.error_on_unknown_keys = false}>(lines, text))
		return {};
	vector<Entry> entries{};
	for(Line& line : lines) {
		Entry entry{.id_ = std::move(line.id),
			.result_     = Feed::from_string(line.result),
			.updated_    = {},
			.is_loading_ = line.loading};
		if(line.updated > 0)
			entry.updated_ = system_clock::time_point{seconds{line.updated}};
		entries.push_back(std::move(entry));
	}
	return entries;
}

void remove() {
	if(const string path{get_path()}; !path.empty())
		unlink(path.c_str());
}

string format_age(system_clock::duration age) {
	const auto count{
		[](auto n, string_view one, string_view many) { return format("{} {} ago", n, n == 1 ? one : many); }};
	if(age < 1min)
		return "just now";
	if(age < 1h)
		return count(floor<minutes>(age).count(), "min", "min");
	if(age < days{1})
		return count(floor<hours>(age).count(), "hour", "hours");
	return count(floor<days>(age).count(), "day", "days");
}

}
