#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <ranges>
#include <set>
#include <system_error>
#include <utility>

#include <unistd.h>

#include "backend/apps/apps.hpp"

using namespace std;
namespace Fs = std::filesystem;

namespace {

constexpr size_t k_max_apps{2000};

string get_env(const char* name) {
	const char* const value{getenv(name)};
	return value ? value : "";
}

string_view trim(string_view s) {
	const auto begin{s.find_first_not_of(" \t\r")};
	return begin == string_view::npos ? string_view{} : s.substr(begin, s.find_last_not_of(" \t\r") - begin + 1);
}

bool is_listed(string_view list, string_view word) {
	return !word.empty() && ranges::any_of(views::split(list, ';'), [word](const auto part) { return string_view{part} == word; });
}

// The suffixes of a localized key from most to least specific: "[de_AT]", "[de]", "".
vector<string> get_locales() {
	string locale{};
	for(const char* const name : {"LC_ALL", "LC_MESSAGES", "LANG"})
		if(locale = get_env(name); !locale.empty())
			break;
	locale.resize(min(locale.size(), locale.find_first_of(".@")));
	vector<string> out{};
	if(!locale.empty() && locale != "C" && locale != "POSIX") {
		out.push_back(format("[{}]", locale));
		if(const auto at{locale.find('_')}; at != string::npos)
			out.push_back(format("[{}]", locale.substr(0, at)));
	}
	out.emplace_back();
	return out;
}

// A value that comes in several languages.
struct Localized {
	string value_{};
	size_t rank_{~size_t{}};

	void offer(string_view suffix, string_view value, const vector<string>& locales) {
		if(const auto rank{static_cast<size_t>(ranges::find(locales, suffix) - locales.begin())}; rank < locales.size() && rank < rank_) {
			rank_  = rank;
			value_ = value;
		}
	}
};

// "\s", "\n", "\t" and "\\" of any string value.
string unescape(string_view s) {
	string out{};
	for(size_t i{}; i < s.size(); ++i) {
		if(s[i] != '\\' || i + 1 == s.size()) {
			out += s[i];
			continue;
		}
		switch(s[++i]) {
			case 's': out += ' '; break;
			case 'n': out += '\n'; break;
			case 't': out += '\t'; break;
			case 'r': out += '\r'; break;
			case '\\': out += '\\'; break;
			default: (out += '\\') += s[i]; // belongs to the quoting of Exec
		}
	}
	return out;
}

optional<Apps::App> read_entry(const Fs::path& path, string id, const vector<string>& locales, string_view desktops) {
	ifstream in{path};
	Localized name{}, generic{}, keywords{};
	string    exec{}, try_exec{}, only{}, never{};
	Apps::App app{.id_ = std::move(id)};
	bool      is_in_group{}, is_app{}, is_hidden{};
	for(string raw; getline(in, raw);) {
		const string_view line{trim(raw)};
		if(line.starts_with('[')) {
			if(is_in_group)
				break; // actions and the like have names of their own
			is_in_group = line == "[Desktop Entry]";
			continue;
		}
		const auto at{line.find('=')};
		if(!is_in_group || line.starts_with('#') || at == string_view::npos)
			continue;
		const string_view full{trim(line.substr(0, at))};
		const string_view value{trim(line.substr(at + 1))};
		const auto        bracket{min(full.find('['), full.size())};
		const string_view key{full.substr(0, bracket)};
		const string_view suffix{full.substr(bracket)};
		if(key == "Name")
			name.offer(suffix, value, locales);
		else if(key == "GenericName")
			generic.offer(suffix, value, locales);
		else if(key == "Keywords")
			keywords.offer(suffix, value, locales);
		else if(key == "Type")
			is_app = value == "Application";
		else if(key == "Exec")
			exec = unescape(value);
		else if(key == "TryExec")
			try_exec = unescape(value);
		else if(key == "Icon")
			app.icon_ = unescape(value);
		else if(key == "Path")
			app.folder_ = unescape(value);
		else if(key == "Terminal")
			app.needs_terminal_ = value == "true";
		else if(key == "NoDisplay" || key == "Hidden")
			is_hidden = is_hidden || value == "true";
		else if(key == "OnlyShowIn")
			only = value;
		else if(key == "NotShowIn")
			never = value;
	}
	const auto is_here = [desktops](string_view list) {
		return ranges::any_of(views::split(desktops, ':'), [list](const auto desktop) { return is_listed(list, string_view{desktop}); });
	};
	app.name_ = unescape(name.value_);
	if(!is_app || is_hidden || app.name_.empty() || exec.empty() || (!only.empty() && !is_here(only)) || is_here(never) ||
		(!try_exec.empty() && Apps::find_program(try_exec).empty()))
		return {};
	app.command_ = Apps::split_exec(exec, app.name_, app.icon_);
	if(app.command_.empty())
		return {};
	app.folded_name_    = Apps::fold(app.name_);
	app.folded_program_ = Apps::fold(Fs::path{app.command_.front()}.filename().string());
	app.folded_words_   = Apps::fold(generic.value_ + ";" + keywords.value_);
	return app;
}

}

namespace Apps {

vector<string> get_data_folders() {
	vector<string> out{};
	if(const string own{get_env("XDG_DATA_HOME")}; !own.empty())
		out.push_back(own);
	else if(const string home{get_env("HOME")}; !home.empty())
		out.push_back(home + "/.local/share");
	string shared{get_env("XDG_DATA_DIRS")};
	if(shared.empty())
		shared = "/usr/local/share:/usr/share";
	for(const auto part : views::split(shared, ':'))
		if(string folder{string_view{part}}; folder.starts_with('/')) {
			while(folder.size() > 1 && folder.ends_with('/'))
				folder.pop_back();
			if(!ranges::contains(out, folder))
				out.push_back(std::move(folder));
		}
	return out;
}

string find_program(string_view name) {
	if(name.empty())
		return {};
	if(name.contains('/'))
		return access(string{name}.c_str(), X_OK) == 0 ? string{name} : string{};
	string path{get_env("PATH")};
	if(path.empty())
		path = "/usr/local/bin:/usr/bin";
	for(const auto part : views::split(path, ':'))
		if(string file{format("{}/{}", string_view{part}, name)}; !part.empty() && access(file.c_str(), X_OK) == 0)
			return file;
	return {};
}

vector<string> split_exec(string_view exec, const string& name, const string& icon) {
	vector<string> out{};
	string         word{};
	bool           is_word{}, is_quoted{};
	const auto     finish = [&] {
		if(exchange(is_word, false))
			out.push_back(std::move(word));
		word.clear();
	};
	for(size_t i{}; i < exec.size(); ++i) {
		const char c{exec[i]};
		if(c == '"') {
			is_quoted = !is_quoted;
			is_word   = true;
		} else if(c == '\\' && i + 1 < exec.size()) {
			word += exec[++i];
			is_word = true;
		} else if(!is_quoted && (c == ' ' || c == '\t')) {
			finish();
		} else if(c == '%' && i + 1 < exec.size()) {
			switch(exec[++i]) {
				case '%': word += '%'; is_word = true; break;
				case 'c': word += name; is_word = true; break;
				case 'i':
					if(!icon.empty()) {
						finish();
						out.emplace_back("--icon");
						out.push_back(icon);
					}
					break;
				default: break; // files and links that nobody gave, and codes of long ago
			}
		} else {
			word += c;
			is_word = true;
		}
	}
	finish();
	return out;
}

vector<string> find_terminal() {
	struct Terminal {
		const char* name_{};
		const char* option_{}; // before the command, or none
	};
	constexpr array k_terminals{Terminal{"xdg-terminal-exec", ""}, Terminal{"kitty", ""}, Terminal{"foot", ""}, Terminal{"ghostty", "-e"},
		Terminal{"alacritty", "-e"}, Terminal{"wezterm", "-e"}, Terminal{"konsole", "-e"}, Terminal{"gnome-terminal", "--"},
		Terminal{"ptyxis", "--"}, Terminal{"xfce4-terminal", "-x"}, Terminal{"st", "-e"}, Terminal{"xterm", "-e"}};
	const auto words = [](const string& program, string_view option) {
		return option.empty() ? vector{program} : vector{program, string{option}};
	};
	if(const string own{find_program(get_env("TERMINAL"))}; !own.empty()) {
		const auto* const known{ranges::find(k_terminals, Fs::path{own}.filename().string(), [](const Terminal& t) { return string{t.name_}; })};
		return words(own, known == k_terminals.end() ? "-e" : known->option_);
	}
	for(const Terminal& t : k_terminals)
		if(const string program{find_program(t.name_)}; !program.empty())
			return words(program, t.option_);
	return {};
}

vector<App> read_all(const stop_token& token) {
	const vector<string> locales{get_locales()};
	const string         desktops{get_env("XDG_CURRENT_DESKTOP")};
	vector<App>          out{};
	set<string>          seen{}; // an entry hides those of the same name further down, even when it is hidden itself
	for(const string& folder : get_data_folders()) {
		const Fs::path root{folder + "/applications"};
		error_code     ec{};
		for(Fs::recursive_directory_iterator it{root, Fs::directory_options::follow_directory_symlink, ec}, end;
			!ec && it != end && !token.stop_requested() && out.size() < k_max_apps; it.increment(ec)) {
			if(it->path().extension() != ".desktop")
				continue;
			string id{it->path().lexically_relative(root).replace_extension().string()};
			ranges::replace(id, '/', '-');
			if(!seen.insert(id).second)
				continue;
			if(auto app{read_entry(it->path(), std::move(id), locales, desktops)})
				out.push_back(std::move(*app));
		}
	}
	ranges::sort(out, {}, [](const App& app) { return pair{string_view{app.folded_name_}, string_view{app.id_}}; });
	return out;
}

}
