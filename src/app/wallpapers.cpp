#include "app/wallpapers.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>

#include <unistd.h>

#include "config/config.hpp"
#include "utils/log.hpp"
#include "utils/memory.hpp"
#include "utils/run_program.hpp"
#include "utils/worker.hpp"

using namespace std;
namespace Fs = std::filesystem;

namespace {

constexpr size_t  k_max_entries{500};
constexpr array   k_folders{"Wallpaper", "Wallpapers", "Pictures/Wallpapers", "Pictures/Wallpaper"};
constexpr array   k_types{".jpg", ".jpeg", ".png", ".bmp", ".gif"}; // what we can make a thumbnail of
constexpr array   k_tools{"awww", "swww"};                          // the same program before and after its new name
constexpr string_view k_showing{"currently displaying: image: "};

struct Listing {
	vector<string> paths_{};
	string         tool_{};
	string         current_{};
};

Utils::Worker                    worker{};
vector<Wallpapers::Entry>        entries{};
string                           tool{};
string                           current{};
Wallpapers::Status               status{};
int                              thumb_width{};
int                              thumb_height{};
atomic<unsigned>                 session{}; // answers of an earlier one are dropped
void (*listener)(){};

/// @brief A folder chosen here, until the settings are read again.
struct Chosen {
	string path_{};
	string before_{}; // what the settings said
};
optional<Chosen> chosen_here{};

string get_home() {
	const char* const home{getenv("HOME")};
	return home && *home == '/' ? home : "";
}

string find_folder() {
	const string  home{get_home()};
	const string& chosen{Config::get_config().wallpaper_folder};
	if(chosen_here && chosen_here->before_ != chosen)
		chosen_here.reset();
	if(chosen_here)
		return chosen_here->path_;
	if(!chosen.empty())
		return chosen.starts_with("~/") ? home + chosen.substr(1) : chosen;
	error_code ec{};
	for(const char* const name : k_folders)
		if(const string path{home + "/" + name}; Fs::is_directory(path, ec))
			return path;
	return home + "/" + k_folders.front();
}

string find_tool() {
	const char* const path{getenv("PATH")};
	for(const char* const name : k_tools)
		for(string_view rest{path ? path : "/usr/bin"}; !rest.empty();) {
			const size_t end{rest.find(':')};
			const string file{string{rest.substr(0, end)} + "/" + name};
			if(access(file.c_str(), X_OK) == 0)
				return file;
			rest = end == string_view::npos ? string_view{} : rest.substr(end + 1);
		}
	return {};
}

bool is_picture(const Fs::path& path) {
	string type{path.extension().string()};
	ranges::transform(type, type.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	return ranges::contains(k_types, type) && !path.filename().string().starts_with('.');
}

size_t count_pictures(const Fs::path& folder) {
	error_code ec{};
	size_t     count{};
	for(Fs::directory_iterator it{folder, ec}, end; !ec && it != end && count < k_max_entries; it.increment(ec))
		if(error_code type{}; is_picture(it->path()) && it->is_regular_file(type))
			++count;
	return count;
}

Wallpapers::Place look_into(Fs::path path, const stop_token& token) {
	error_code ec{};
	while(!Fs::is_directory(path, ec) && path.has_relative_path())
		path = path.parent_path();
	Wallpapers::Place out{.path_ = path.string(), .folders_ = {}, .pictures_ = count_pictures(path)};
	for(Fs::directory_iterator it{path, ec}, end;
		!ec && it != end && !token.stop_requested() && out.folders_.size() < k_max_entries; it.increment(ec)) {
		error_code type{};
		string     name{it->path().filename().string()};
		if(!name.starts_with('.') && it->is_directory(type))
			out.folders_.push_back({.name_ = std::move(name), .pictures_ = count_pictures(it->path())});
	}
	ranges::sort(out.folders_, [](const Wallpapers::Folder& a, const Wallpapers::Folder& b) {
		return ranges::lexicographical_compare(a.name_, b.name_, {}, [](unsigned char c) { return tolower(c); }, [](unsigned char c) { return tolower(c); });
	});
	return out;
}

Listing list(const string& folder, const stop_token& token) {
	Listing    out{.paths_ = {}, .tool_ = find_tool(), .current_ = {}};
	error_code ec{};
	for(Fs::directory_iterator it{folder, ec}, end; !ec && it != end && out.paths_.size() < k_max_entries; it.increment(ec))
		if(error_code type{}; is_picture(it->path()) && it->is_regular_file(type))
			out.paths_.push_back(it->path().string());
	ranges::sort(out.paths_, [](const string& a, const string& b) {
		return ranges::lexicographical_compare(a, b, {}, [](unsigned char c) { return tolower(c); }, [](unsigned char c) { return tolower(c); });
	});
	if(out.tool_.empty())
		return out;
	// "DP-1: 2560x1440, scale: 1, currently displaying: image: /home/me/Wallpaper/frog.jpg"
	const string answer{Utils::run_program({out.tool_, "query"}, token).value_or("")};
	if(const auto at{answer.find(k_showing)}; at != string::npos) {
		const auto begin{at + k_showing.size()};
		out.current_ = answer.substr(begin, answer.find('\n', begin) - begin);
	}
	return out;
}

void tell() {
	if(listener)
		listener();
}

}

namespace Wallpapers {

void open(int width, int height, void (*arg_listener)()) {
	close();
	thumb_width  = width;
	thumb_height = height;
	listener     = arg_listener;
	worker.post([folder = find_folder(), id = session.load()](const stop_token& token) -> Utils::Worker::Finish {
		return [id, listing = list(folder, token)]() mutable {
			if(id != session)
				return;
			for(string& path : listing.paths_)
				entries.push_back({.path_ = std::move(path), .thumb_ = {}, .is_asked_ = false});
			tool    = std::move(listing.tool_);
			current = std::move(listing.current_);
			status  = tool.empty() ? Status::NoTool : entries.empty() ? Status::Empty : Status::Ready;
			tell();
		};
	});
}

void close() {
	++session;
	listener = nullptr;
	Utils::release(entries);
	status = Status::Loading;
}

Status get_status() {
	return status;
}

string get_folder() {
	return find_folder();
}

string shorten(const string& path) {
	const string home{get_home()};
	return !home.empty() && (path == home || path.starts_with(home + "/")) ? "~" + path.substr(home.size()) : path;
}

string get_folder_name() {
	return shorten(find_folder());
}

void browse(const string& path, void (*on_done)(Place place)) {
	worker.post([path, on_done](const stop_token& token) -> Utils::Worker::Finish {
		return [on_done, place = look_into(path, token)]() mutable { on_done(std::move(place)); };
	});
}

void use_folder(const string& path) {
	chosen_here = Chosen{.path_ = path, .before_ = Config::get_config().wallpaper_folder};
	worker.post([name = shorten(path)](const stop_token&) -> Utils::Worker::Finish {
		if(!Config::change([&name](Config::AnglandConfig& c) { c.wallpaper_folder = name; }))
			Log::logger(Log::LogLevel::Warning, "Wallpapers: the folder could not be saved");
		return {};
	});
}

span<Entry> get_entries() {
	return entries;
}

size_t get_current() {
	return static_cast<size_t>(ranges::find(entries, current, &Entry::path_) - entries.begin());
}

void want_thumb(size_t index) {
	if(index >= entries.size() || exchange(entries[index].is_asked_, true))
		return;
	worker.post([path = entries[index].path_, index, id = session.load(), w = thumb_width, h = thumb_height](
					const stop_token&) -> Utils::Worker::Finish {
		if(id != session)
			return {}; // the page was closed before its turn
		return [index, id, pixels = Image::load_cover(path.c_str(), w, h)]() mutable {
			if(id != session || !pixels || index >= entries.size())
				return;
			entries[index].thumb_ = std::move(*pixels);
			tell();
		};
	});
}

void choose(size_t index) {
	if(index >= entries.size() || tool.empty())
		return;
	current = entries[index].path_;
	worker.post([program = tool, path = current](const stop_token& token) -> Utils::Worker::Finish {
		// It spreads from where the island is.
		const auto answer{Utils::run_program({program, "img", "--transition-type", "grow", "--transition-pos", "0.5,0.98", "--transition-duration",
							 "1.1", "--transition-fps", "120", "--transition-bezier", ".3,0,.15,1", "--", path},
			token)};
		if(!answer)
			Log::logger(Log::LogLevel::Warning, "Wallpapers: {} did not take the picture", program);
		return {};
	});
}

void shutdown() {
	close();
	worker.stop();
}

int get_fd() {
	return worker.get_fd();
}

void process() {
	worker.process();
}

}
