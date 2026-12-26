#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <print>
#include <source_location>
#include <string>
#include <vector>

#include <unistd.h>

#include "backend/apps/apps.hpp"

using namespace std;
namespace Fs = std::filesystem;

namespace {

int failures{};

void check(bool is_true, string_view what, source_location at = source_location::current()) {
	if(is_true)
		return;
	++failures;
	println(stderr, "{}:{}: {}", at.file_name(), at.line(), what);
}

#define CHECK(...) check((__VA_ARGS__), #__VA_ARGS__)

using Words = vector<string>;

void write(const Fs::path& path, string_view text) {
	Fs::create_directories(path.parent_path());
	ofstream{path} << text;
}

string get_names(const vector<Apps::App>& apps, const vector<size_t>& found) {
	string out{};
	for(const size_t i : found)
		out += apps[i].name_ + ";";
	return out;
}

}

int main() {
	const auto split = [](string_view exec) { return Apps::split_exec(exec, "My App", "icon"); };
	CHECK(split("firefox %u") == Words{"firefox"});
	CHECK(split("env A=1 \"/opt/My App/run\" --x=\"a b\" %F") == Words{"env", "A=1", "/opt/My App/run", "--x=a b"});
	CHECK(split(R"(sh -c "echo \"\$HOME\" 100%%")") == Words{"sh", "-c", "echo \"$HOME\" 100%"});
	CHECK(split("app %i %c") == Words{"app", "--icon", "icon", "My App"});
	CHECK(split("app \"\" ") == Words{"app", ""});
	CHECK(split("app --file=%f") == Words{"app", "--file="});
	CHECK(split("").empty());
	CHECK(Apps::fold("Éclipse ÜBER") == "eclipse uber");

	const Fs::path root{Fs::temp_directory_path() / format("angland-apps-{}", getpid())};
	setenv("XDG_DATA_HOME", (root / "own").c_str(), 1);
	setenv("XDG_DATA_DIRS", (root / "shared/").c_str(), 1);
	setenv("XDG_STATE_HOME", (root / "state").c_str(), 1);
	setenv("XDG_CURRENT_DESKTOP", "Hyprland", 1);
	setenv("LC_ALL", "de_AT.UTF-8", 1);
	const auto entry = [&root](const char* place, const char* name, string_view more) {
		write(root / place / "applications" / format("{}.desktop", name), format("# c\n[Desktop Entry]\nType=Application\nExec=sh\n{}\n[Desktop Action x]\nName=Wrong\nExec=wrong\n", more));
	};
	entry("shared", "files", "Name=Files\nName[de]=Dateien\nGenericName=File Manager\nKeywords=folder;disk;");
	entry("shared", "firefox", "Name=Firefox\nExec=firefox %u\nKeywords=Internet;WWW;");
	entry("shared", "code", "Name=Visual Studio Code\nExec=/usr/bin/code %F");
	entry("shared", "sub/term", "Name=Htop\nTerminal=true\nPath=/tmp");
	entry("shared", "hidden", "Name=A\nNoDisplay=true");
	entry("shared", "gnome", "Name=B\nOnlyShowIn=GNOME;");
	entry("shared", "nothere", "Name=C\nNotShowIn=KDE;Hyprland;");
	entry("shared", "missing", "Name=D\nTryExec=surely-not-installed");
	entry("shared", "gone", "Name=E");
	entry("own", "gone", "Name=E\nHidden=true"); // the user took it away
	entry("shared", "link", "Name=F\nType=Link");
	const auto apps{Apps::read_all({})};
	vector<size_t> all{};
	for(size_t i{}; i < apps.size(); ++i)
		all.push_back(i);
	CHECK(get_names(apps, all) == "Dateien;Firefox;Htop;Visual Studio Code;");
	CHECK(apps.size() == 4 && apps[2].id_ == "sub-term" && apps[2].needs_terminal_ && apps[2].folder_ == "/tmp");

	Apps::Uses uses{};
	const auto found = [&](string_view query, int64_t now = 0) { return get_names(apps, Apps::find(apps, uses, now, query)); };
	CHECK(found("fir") == "Firefox;");
	CHECK(found("FIREFOX ") == "Firefox;");
	CHECK(found("vsc") == "Visual Studio Code;");
	CHECK(found("studio vis") == "Visual Studio Code;");
	CHECK(found("code") == "Visual Studio Code;");
	CHECK(found("frfx") == "Firefox;");
	CHECK(found("folder") == "Dateien;");
	CHECK(found("folder fire").empty());
	CHECK(found("10+12").empty());

	constexpr int64_t k_day{24 * 3600};
	for(int i{}; i < 3; ++i)
		Apps::add_use(uses, "sub-term", 100 * k_day);
	Apps::add_use(uses, "firefox", 100 * k_day);
	CHECK(found("", 100 * k_day) == "Htop;Firefox;Dateien;Visual Studio Code;");
	Apps::add_use(uses, "firefox", 140 * k_day);
	CHECK(found("", 140 * k_day) == "Firefox;Htop;Dateien;Visual Studio Code;");
	CHECK(Apps::write_uses(uses));
	CHECK(Apps::read_uses().size() == 2);
	CHECK((Fs::status(root / "state/angland/apps.json").permissions() & Fs::perms::others_read) == Fs::perms::none);
	write(root / "state/angland/apps.json", "{broken");
	CHECK(Apps::read_uses().empty());

	write(root / "own/icons/hicolor/32x32/apps/a.png", "x");
	write(root / "shared/icons/hicolor/128x128/apps/a.png", "x");
	write(root / "shared/icons/hicolor/512x512/apps/a.png", "x");
	write(root / "shared/icons/Papirus/64x64/apps/b.svg", "x");
	write(root / "own/icons/hicolor/32x32/apps/b.png", "x");
	write(root / "shared/pixmaps/c.png", "x");
	CHECK(Apps::find_icon("a", 48).ends_with("128x128/apps/a.png"));
	CHECK(Apps::find_icon("a.png", 200).ends_with("512x512/apps/a.png"));
	CHECK(Apps::find_icon("b", 48).ends_with("Papirus/64x64/apps/b.svg"));
	CHECK(Apps::find_icon("c", 48).ends_with("pixmaps/c.png"));
	CHECK(Apps::find_icon("nothing", 48).empty() && Apps::find_icon("../a", 48).empty() && Apps::find_icon("/nowhere.png", 48).empty());

	Fs::remove_all(root);
	return failures;
}
