#include "config.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

#include "utils/color_json.hpp"
#include "utils/log.hpp"

using namespace std;

namespace {

using Entries = vector<pair<string, glz::raw_json> >;

constexpr glz::opts k_read_opts{.error_on_unknown_keys = false};

Config::AnglandConfig config{};
int                   watch_fd{-1};
string                target_name{};
vector<string>        changed_names{};

void report(const char* what, const string& path, const string& error, source_location location) {
	Log::logger(Log::LogLevel::Error,
		"{}:{}: Failed to {} config.\n\tpath={}, error={}",
		location.file_name(),
		location.line(),
		what,
		path,
		error);
}

/// @brief Swaps `text` in for the file in one step, so nobody ever reads half of it; returns 0 or an errno value.
int replace_file(const filesystem::path& path, string_view text) {
	// A config kept in a dotfiles folder is a link: replace what it points to, not the link.
	error_code             ec{};
	const bool             has_file{filesystem::exists(path, ec)};
	const filesystem::path target{has_file ? filesystem::canonical(path, ec) : path};
	if(ec)
		return ec.value();
	struct stat info{};
	info.st_mode = 0644;
	// Renaming would get around a read-only file, which the user may have made read-only on purpose.
	if(has_file && (access(target.c_str(), W_OK) == -1 || stat(target.c_str(), &info) == -1))
		return errno;

	string    temp{target.string() + ".XXXXXX"};
	const int fd{mkostemp(temp.data(), O_CLOEXEC)};
	if(fd == -1)
		return errno;
	int error{};
	while(!text.empty() && error == 0) {
		if(const ssize_t n{::write(fd, text.data(), text.size())}; n >= 0)
			text.remove_prefix(static_cast<size_t>(n));
		else if(errno != EINTR)
			error = errno;
	}
	if(error == 0 && (fchmod(fd, info.st_mode & 07777) == -1 || fsync(fd) == -1))
		error = errno;
	if(close(fd) == -1 && error == 0)
		error = errno;
	if(error == 0 && rename(temp.c_str(), target.c_str()) == -1)
		error = errno;
	if(error != 0)
		unlink(temp.c_str());
	return error;
}

}

namespace Config {

filesystem::path get_path() {
	const char* const home{getenv("HOME")};
	if(home == nullptr)
		Log::fatal("HOME is not set");

	return filesystem::path(home) / ".config" / "angland" / "config.json";
}

bool has_config() {
	error_code ec{};
	return filesystem::exists(get_path(), ec);
}

void init() {
	const auto is_blank{[] {
			ifstream     file{get_path()};
			const string text{istreambuf_iterator<char>{file}, istreambuf_iterator<char>{}};
			return text.find_first_not_of(" \t\r\n") == string::npos;
		},
	};

	if(has_config() && !is_blank()) {
		// Only write back when a key has to be added, so the file is not reformatted on every start.
		Entries file_entries{};
		Entries own{};
		string  json{};
		// Read apart: a wrong value ends the reading, and what comes after it would be lost.
		AnglandConfig next{};
		if(!read(next))
			return;
		config = std::move(next);
		if(glz::read_file_json<k_read_opts>(file_entries, get_path().string(), string{}) ||
			glz::write_json(config, json) || glz::read_json(own, json))
			return;

		const bool missing_key{ranges::any_of(own,
				[&](const auto& entry) {
					return ranges::find(file_entries, entry.first, &pair<string, glz::raw_json>::first) == file_entries.
						end();
				}),
		};
		if(missing_key)
			write(config);
		return;
	}

	const filesystem::path config_path{get_path()};
	error_code             ec{};
	filesystem::create_directories(config_path.parent_path(), ec);
	if(ec) {
		report("create directory for", config_path.string(), ec.message(), source_location::current());
		return;
	}

	string text{};
	if(const auto error{glz::write<glz::opts{.prettify = true}>(config, text)})
		report("serialize", config_path.string(), glz::format_error(error), source_location::current());
	else if(const int code{replace_file(config_path, text)}; code != 0)
		report("save", config_path.string(), strerror(code), source_location::current());
}

int watch() {
	if(watch_fd != -1)
		return watch_fd;
	watch_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	// The folder, not the file: editors and the settings app may replace the file instead of writing into it.
	if(watch_fd != -1 &&
		inotify_add_watch(watch_fd,
			get_path().parent_path().c_str(),
			IN_CLOSE_WRITE | IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE) == -1) {
		close(watch_fd);
		watch_fd = -1;
	}
	// A linked file changes in its own folder. Adding the same folder twice is harmless.
	error_code ec{};
	if(const auto target{filesystem::canonical(get_path(), ec)}; watch_fd != -1 && !ec) {
		target_name = target.filename().string();
		static_cast<void>(
			inotify_add_watch(watch_fd, target.parent_path().c_str(), IN_CLOSE_WRITE | IN_MOVED_TO | IN_MASK_ADD));
	}
	if(watch_fd == -1)
		Log::logger(Log::LogLevel::Warning, "Config: cannot watch for changes: {}", strerror(errno));
	return watch_fd;
}

bool reload() {
	alignas(inotify_event) array<char, 4096> buffer{};
	const string                             name{get_path().filename().string()};
	bool                                     is_ours{};
	changed_names.clear();
	for(ssize_t n; (n = ::read(watch_fd, buffer.data(), buffer.size())) > 0;) {
		for(ssize_t at{}; at < n;) {
			const auto* const event{reinterpret_cast<const inotify_event*>(buffer.data() + at)};
			if(event->len > 0) {
				// A deleted config file keeps the last settings.
				is_ours |= (event->mask & (IN_CLOSE_WRITE | IN_MOVED_TO)) != 0 &&
					(name == event->name || target_name == event->name);
				if(changed_names.size() < 16 && !ranges::contains(changed_names, string_view{event->name}))
					changed_names.emplace_back(event->name);
			}
			at += static_cast<ssize_t>(sizeof(inotify_event) + event->len);
		}
	}
	if(!is_ours)
		return false;
	AnglandConfig next{};
	if(!read(next) || next == config)
		return false;
	config = std::move(next);
	return true;
}

bool take_change(string_view name) {
	return erase(changed_names, name) > 0;
}

const AnglandConfig& get_config() {
	return config;
}

template<typename T>
bool read(T& t, source_location location) {
	const string config_path{get_path().string()};

	if(const auto error{glz::read_file_json<k_read_opts>(t, config_path, string{})}) {
		report("load", config_path, glz::format_error(error), location);
		return false;
	}
	return true;
}

template<typename T>
bool write(const T& t, source_location location) {
	const filesystem::path config_path{get_path()};
	const string           path_str{config_path.string()};

	Entries entries{};
	if(has_config()) {
		if(const auto error{glz::read_file_json<k_read_opts>(entries, path_str, string{})}) {
			report("load", path_str, glz::format_error(error), location);
			return false;
		}
		// What cannot be read was never taken over, so it must not be written over either.
		if(AnglandConfig known{}; !read(known, location))
			return false;
	}

	// A raw value keeps the whitespace around it, e.g. the newline before a closing brace.
	for(auto& value : entries | views::values) {
		auto&      text{value.str};
		const auto first{text.find_first_not_of(" \t\r\n")};
		text = first == string::npos ? string{} : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
	}

	string  json{};
	Entries own{};
	if(const auto error{glz::write_json(t, json)}) {
		report("serialize", path_str, glz::format_error(error), location);
		return false;
	}
	static_cast<void>(glz::read_json(own, json));

	for(auto& [key, value] : own) {
		if(auto it{ranges::find(entries, key, &pair<string, glz::raw_json>::first)}; it != entries.end())
			it->second = std::move(value);
		else
			entries.emplace_back(key, std::move(value));
	}

	error_code ec{};
	filesystem::create_directories(config_path.parent_path(), ec);
	if(ec) {
		report("create directory for", path_str, ec.message(), location);
		return false;
	}

	string text{};
	if(const auto error{glz::write<glz::opts{.prettify = true}>(entries, text)}) {
		report("serialize", path_str, glz::format_error(error), location);
		return false;
	}
	if(const int error{replace_file(config_path, text)}; error != 0) {
		report("save", path_str, strerror(error), location);
		return false;
	}
	return true;
}

bool change(void (*edit)(AnglandConfig&, string_view), string_view value) {
	AnglandConfig next{};
	if(has_config() && !read(next))
		return false;
	edit(next, value);
	return write(next);
}

template bool read<AnglandConfig>(AnglandConfig&, source_location);

template bool write<AnglandConfig>(const AnglandConfig&, source_location);

}
