#include "backend/devices/recent.hpp"

#include <cstdio>
#include <string_view>
#include <utility>

#include <fcntl.h>
#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>
#include <unistd.h>

#include "backend/ipc.hpp"

using namespace std;

namespace Recent {

/// @brief Entry as it is written.
struct Line {
	string key{};
	string name{};
	string icon{};
};

string get_path() {
	const auto address{Ipc::Island::get_address()};
	if(!address)
		return {};
	string                path{address->sun_path};
	constexpr string_view k_end{".sock"};
	if(path.ends_with(k_end))
		path.resize(path.size() - k_end.size());
	return path + "-devices.json";
}

void save(const vector<Entry>& entries) {
	const string path{get_path()};
	if(path.empty())
		return;
	vector<Line> lines{};
	for(const Entry& e : entries)
		lines.push_back({.key = e.key_, .name = e.name_, .icon = string{Devices::get_name(e.kind_)}});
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
	string        text(size_t{32} * 1024, '\0');
	const ssize_t size{read(fd, text.data(), text.size())};
	close(fd);
	if(size <= 0)
		return {};
	text.resize(static_cast<size_t>(size));
	vector<Line> lines{};
	if(glz::read<glz::opts{.error_on_unknown_keys = false}>(lines, text))
		return {};
	vector<Entry> entries{};
	for(Line& line : lines)
		if(const auto kind{Devices::find_kind(line.icon)}; kind && !line.key.empty())
			entries.push_back({.key_ = std::move(line.key), .name_ = std::move(line.name), .kind_ = *kind});
	return entries;
}

void remove() {
	if(const string path{get_path()}; !path.empty())
		unlink(path.c_str());
}

}
