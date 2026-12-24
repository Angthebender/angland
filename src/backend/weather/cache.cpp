#include "backend/weather/cache.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#include <fcntl.h>
#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>
#include <unistd.h>

using namespace std;
using namespace std::chrono;

namespace WeatherCache {

struct File {
	int64_t       updated{}; // seconds since 1970
	double        latitude{};
	double        longitude{};
	glz::raw_json answer{};
};

string get_path() {
	const char* const cache{getenv("XDG_CACHE_HOME")};
	const char* const home{getenv("HOME")};
	if(cache && *cache == '/')
		return string{cache} + "/angland/weather.json";
	return home && *home == '/' ? string{home} + "/.cache/angland/weather.json" : string{};
}

bool save(const OpenMeteo::Place& place, sys_seconds updated, string_view answer) {
	const string path{get_path()};
	if(path.empty())
		return false;
	const File file{.updated = updated.time_since_epoch().count(),
		.latitude            = place.latitude_,
		.longitude           = place.longitude_,
		.answer              = glz::raw_json{string{answer}}};
	string     text{};
	if(glz::write_json(file, text))
		return false;
	error_code ec{};
	filesystem::create_directories(filesystem::path{path}.parent_path(), ec);
	const string temp{path + ".new"};
	const int    fd{open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600)};
	if(fd == -1)
		return false;
	const bool is_written{write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size())};
	close(fd);
	if(is_written && rename(temp.c_str(), path.c_str()) == 0)
		return true;
	unlink(temp.c_str());
	return false;
}

optional<Entry> load() {
	const int fd{open(get_path().c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC)};
	if(fd == -1)
		return {};
	string        text(size_t{256} * 1024, '\0');
	const ssize_t size{read(fd, text.data(), text.size())};
	close(fd);
	if(size <= 0)
		return {};
	text.resize(static_cast<size_t>(size));
	File file{};
	if(glz::read<glz::opts{.error_on_unknown_keys = false}>(file, text))
		return {};
	auto forecast{OpenMeteo::parse_forecast(file.answer.str)};
	if(!forecast)
		return {};
	return Entry{.place_ = {.latitude_ = file.latitude, .longitude_ = file.longitude},
		.updated_        = sys_seconds{seconds{file.updated}},
		.forecast_       = std::move(*forecast)};
}

}
