#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <system_error>

#include <unistd.h>

#include "backend/apps/apps.hpp"
#include "utils/run_program.hpp"

using namespace std;
namespace Fs = std::filesystem;

namespace {

string get_folder(const char* variable, const char* below_home) {
	if(const char* const own{getenv(variable)}; own && *own == '/')
		return own;
	const char* const home{getenv("HOME")};
	return home && *home == '/' ? format("{}/{}", home, below_home) : string{};
}

bool is_file(const string& path) {
	error_code ec{};
	return Fs::is_regular_file(path, ec);
}

// The icon theme the user picked for their programs.
string read_chosen_theme() {
	const string config{get_folder("XDG_CONFIG_HOME", ".config")};
	for(const char* const version : {"gtk-4.0", "gtk-3.0"}) {
		ifstream in{format("{}/{}/settings.ini", config, version)};
		for(string line; getline(in, line);)
			if(line.starts_with("gtk-icon-theme-name")) {
				const auto at{line.find('=')};
				if(at == string::npos)
					continue;
				string name{line.substr(at + 1)};
				erase_if(name, [](char c) { return c == ' ' || c == '"' || c == '\r'; });
				if(!name.empty() && !name.contains('/'))
					return name;
			}
	}
	return {};
}

string find_in_theme(const vector<string>& folders, string_view theme, const string& icon) {
	constexpr array k_kinds{"apps", "categories", "devices", "preferences", "places", "legacy", "mimetypes"};
	for(const string& folder : folders) {
		const string root{format("{}/icons/{}", folder, theme)};
		if(error_code ec{}; !Fs::is_directory(root, ec))
			continue;
		for(const char* const kind : k_kinds)
			for(const string& place : {format("scalable/{}", kind), format("64x64/{}", kind), format("{}/64", kind), format("128x128/{}", kind),
					format("{}/48", kind), format("48x48/{}", kind)})
				for(const char* const type : {"svg", "png"})
					if(string path{format("{}/{}/{}.{}", root, place, icon, type)}; is_file(path))
						return path;
	}
	return {};
}

// Where every program puts its own icon.
string find_own(const vector<string>& folders, const string& icon, int side, bool is_small_fine) {
	constexpr array k_sizes{96, 128, 192, 256, 512, 1024, 72, 64, 48, 36, 32}; // the first that is large enough
	const auto      find = [&](int size) -> string {
		for(const string& folder : folders)
			if(string path{format("{0}/icons/hicolor/{1}x{1}/apps/{2}.png", folder, size, icon)}; is_file(path))
				return path;
		return {};
	};
	for(const int size : k_sizes)
		if((size >= side) != is_small_fine)
			if(string path{find(size)}; !path.empty())
				return path;
	return {};
}

uint64_t hash_text(string_view text) {
	uint64_t hash{0xcbf29ce484222325};
	for(const char c : text)
		hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001b3;
	return hash;
}

}

namespace Apps {

string find_icon(const string& icon, int side) {
	if(icon.starts_with('/'))
		return is_file(icon) ? icon : string{};
	if(icon.empty() || icon.contains('/'))
		return {};
	// Some name the file after all.
	string name{icon};
	for(const string_view type : {".png", ".svg", ".xpm"})
		if(name.ends_with(type))
			name.resize(name.size() - type.size());

	const vector<string> folders{get_data_folders()};
	if(string path{find_own(folders, name, side, false)}; !path.empty())
		return path;
	for(const string& folder : folders)
		if(string path{format("{}/icons/hicolor/scalable/apps/{}.svg", folder, name)}; is_file(path))
			return path;
	for(const string& theme : {read_chosen_theme(), "Papirus"s, "breeze"s, "Adwaita"s, "AdwaitaLegacy"s, "gnome"s})
		if(!theme.empty())
			if(string path{find_in_theme(folders, theme, name)}; !path.empty())
				return path;
	if(string path{find_own(folders, name, side, true)}; !path.empty())
		return path;
	for(const string& folder : folders)
		for(const char* const type : {"png", "svg"})
			if(string path{format("{}/pixmaps/{}.{}", folder, name, type)}; is_file(path))
				return path;
	return {};
}

string draw_svg(const string& path, int side, const stop_token& token) {
	const string cache{get_folder("XDG_CACHE_HOME", ".cache")};
	error_code   ec{};
	const auto   size{Fs::file_size(path, ec)};
	const auto   time{ec ? Fs::file_time_type{} : Fs::last_write_time(path, ec)};
	if(ec || cache.empty() || size > 4'000'000)
		return {};
	const string folder{cache + "/angland/icons"};
	const string out{format("{}/{:016x}-{}.png", folder, hash_text(format("{} {} {}", path, size, time.time_since_epoch().count())), side)};
	if(is_file(out))
		return out;
	const string program{find_program("rsvg-convert")};
	if(program.empty())
		return {};
	Fs::create_directories(folder, ec);
	const string temp{format("{}.{}", out, getpid())};
	const string length{to_string(side)};
	if(!Utils::run_program({program, "-w", length, "-h", length, "--keep-aspect-ratio", "-o", temp, path}, token) || !is_file(temp)) {
		Fs::remove(temp, ec);
		return {};
	}
	Fs::rename(temp, out, ec);
	return ec ? string{} : out;
}

}
