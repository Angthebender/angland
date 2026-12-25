#include "backend/plugins/manifest.hpp"

#include <algorithm>
#include <cstdlib>
#include <system_error>
#include <utility>

#include <glaze/json/read.hpp>

#include "config/config.hpp"
#include "utils/log.hpp"

using namespace std;
namespace fs = std::filesystem;

namespace Plugin::Json {

struct Manifest {
	string         name{};
	string         description{};
	string         icon{};
	vector<string> run{};
	vector<string> click{};
	int            every{};
};

struct Line {
	string text{};
	string level{};
	bool   hide{};
};

}

namespace {

constexpr glz::opts k_read_opts{.error_on_unknown_keys = false};
constexpr uintmax_t k_max_manifest{16384};
constexpr uintmax_t k_max_icon{262144}; // it is decoded on the frame loop
constexpr size_t    k_max_plugins{64};

/// @brief Keeps one line of plain text, with single spaces and at most `most` characters; broken UTF-8 is cut off.
string clean(string_view text, size_t most) {
	string out{};
	size_t count{};
	for(size_t i{}; i < text.size() && count < most;) {
		const auto   lead{static_cast<unsigned char>(text[i])};
		const size_t size{lead < 0x80 ? 1u : lead >= 0xC2 && lead < 0xE0 ? 2u : lead >= 0xE0 && lead < 0xF0 ? 3u : lead >= 0xF0 && lead < 0xF5 ? 4u : 0u};
		if(size == 0 || i + size > text.size())
			break;
		const string_view letter{text.substr(i, size)};
		if(ranges::any_of(letter.substr(1), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }))
			break;
		i += size;
		if(size == 1 && (lead <= 0x20 || lead == 0x7F)) {
			if(!out.empty() && out.back() != ' ')
				out += ' ', ++count;
			continue;
		}
		out += letter;
		++count;
	}
	while(out.ends_with(' '))
		out.pop_back();
	return out;
}

}

namespace Plugin {

bool is_valid_id(string_view id) {
	return !id.empty() && id.size() <= 40 && ranges::all_of(id, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
	});
}

optional<Manifest> read_manifest(const fs::path& folder) {
	const fs::path file{folder / "plugin.json"};
	error_code     error{};
	if(!is_valid_id(folder.filename().string()) || !fs::is_regular_file(file, error) || fs::file_size(file, error) > k_max_manifest)
		return nullopt;
	Json::Manifest json{};
	if(const auto problem{glz::read_file_json<k_read_opts>(json, file.string(), string{})}) {
		Log::logger(Log::LogLevel::Warning, "Plugins: {} cannot be read", file.string());
		return nullopt;
	}
	if((json.run.empty() || json.run[0].empty()) && json.click.empty()) {
		Log::logger(Log::LogLevel::Warning, "Plugins: {} has nothing to run", file.string());
		return nullopt;
	}
	Manifest out{.id_ = folder.filename().string(),
		.name_          = clean(json.name, 40),
		.description_   = clean(json.description, 120),
		.run_           = std::move(json.run),
		.click_         = std::move(json.click),
		.every_         = clamp(json.every, 0, k_max_every),
		.folder_        = folder};
	if(out.name_.empty())
		out.name_ = out.id_;
	if(json.icon.ends_with(".png")) {
		const fs::path icon{folder / fs::path{json.icon}.filename()};
		if(fs::is_regular_file(icon, error) && fs::file_size(icon, error) <= k_max_icon)
			out.icon_ = icon.string();
	} else if(is_valid_id(json.icon))
		out.icon_ = json.icon;
	return out;
}

Reading parse_line(string_view line) {
	while(!line.empty() && (line.back() == '\r' || line.back() == ' '))
		line.remove_suffix(1);
	if(line.starts_with('{')) {
		Json::Line json{};
		if(!glz::read<k_read_opts>(json, string{line}))
			return {.text_ = clean(json.text, k_max_text),
				.level_    = json.level == "error" ? Level::Error : json.level == "warning" ? Level::Warning : Level::Normal,
				.is_shown_ = !json.hide};
	}
	Reading out{.text_ = clean(line, k_max_text)};
	out.is_shown_ = !out.text_.empty();
	return out;
}

fs::path get_user_folder() {
	return Config::get_path().parent_path() / "plugins";
}

vector<Manifest> find_all(const fs::path& shipped) {
	vector<Manifest> out{};
	for(const fs::path& parent : {get_user_folder(), shipped}) {
		error_code error{};
		vector<Manifest> found{};
		for(fs::directory_iterator it{parent, error}, end{}; !error && it != end && found.size() < k_max_plugins; it.increment(error))
			if(auto manifest{read_manifest(it->path())}; manifest && !ranges::contains(out, manifest->id_, &Manifest::id_))
				found.push_back(std::move(*manifest));
		ranges::sort(found, {}, &Manifest::name_);
		ranges::move(found, back_inserter(out));
	}
	return out;
}

}
