#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include "config/config.hpp"

namespace Fs = std::filesystem;

namespace {

int failures{};

void check(bool is_ok, const char* what) {
	if(is_ok)
		return;
	++failures;
	std::printf("FAIL: %s\n", what);
}

void put(std::string_view text) {
	Fs::create_directories(Config::get_path().parent_path());
	std::ofstream{Config::get_path()} << text;
}

std::string get() {
	std::ifstream file{Config::get_path()};
	return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

void set_city(Config::AnglandConfig& c, std::string_view city) {
	c.weather_city = city;
}

}

int main() {
	std::string home{(Fs::temp_directory_path() / "angland-config-XXXXXX").string()};
	if(!mkdtemp(home.data()))
		return 1;
	setenv("HOME", home.c_str(), 1);

	constexpr std::string_view k_wrong{R"({"zone":7,"fps":"60","anchor_top":22,"weather_city":"Oslo","notifications":false})"};
	put(k_wrong);
	Config::init();
	check(get() == k_wrong, "a wrong type: init leaves the file alone");
	check(!Config::write(Config::get_config()) && get() == k_wrong, "a wrong type: write refuses");
	check(!Config::change(set_city, "Rome") && get() == k_wrong, "a wrong type: change refuses");

	put("{\"zone\": 7,");
	check(!Config::change(set_city, "Rome") && get() == "{\"zone\": 7,", "broken syntax: change refuses");

	put(R"({"zone":7,"anchor_top":22,"my_own_key":[1,2],"weather_city":"Oslo"})");
	check(Config::change(set_city, "Rome"), "change works");
	const std::string text{get()};
	check(text.contains("\"Rome\"") && text.contains("22") && text.contains("my_own_key"), "change keeps the rest");
	Config::init();
	check(Config::get_config().zone == 7 && Config::get_config().weather_city == "Rome", "init reads it back");

	const Fs::path real{Fs::path{home} / "dotfiles.json"};
	Fs::rename(Config::get_path(), real);
	Fs::create_symlink(real, Config::get_path());
	check(Config::change(set_city, "Bern") && Fs::is_symlink(Config::get_path()) && get().contains("Bern"), "a link stays a link");

	Fs::remove(Config::get_path());
	check(Config::change(set_city, "Lima") && get().contains("Lima"), "a missing file is made");

	Fs::remove_all(home);
	if(failures == 0)
		std::puts("config: ok");
	return failures == 0 ? 0 : 1;
}
