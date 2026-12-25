#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <print>
#include <source_location>
#include <string>

#include "backend/effects/glass.hpp"

using namespace std;

namespace {

int failures{};

void check(bool is_ok, source_location where = source_location::current()) {
	if(is_ok)
		return;
	++failures;
	println(stderr, "{}:{}: failed", where.file_name(), where.line());
}

string read_file() {
	ifstream file{Glass::get_path()};
	return {istreambuf_iterator<char>{file}, istreambuf_iterator<char>{}};
}

void test_build() {
	const string off{Glass::build({.liquid_ = 50, .frost_ = 50, .is_on_ = false})};
	check(off.contains("angland_glass = \"off\"") && !off.contains("hyprglass"));
	const string on{Glass::build({.liquid_ = 75, .frost_ = 10, .is_on_ = true})};
	check(on.contains("angland_glass = \"75/10/1.00/1.00/") && on.contains("hg.layer(\"angland\""));
	// The plugin is optional: the code has to do nothing without it.
	check(on.contains("if hl.plugin.hyprglass then"));
	// Nothing bends or splits at 0.
	const string flat{Glass::build({.liquid_ = 0, .frost_ = 0, .is_on_ = true})};
	check(flat.contains("refraction_strength = 0.000, chromatic_aberration = 0.000") && flat.contains("bevel_strength = 0.000"));
	// Out of range looks like the end of the range.
	const auto body = [](const string& text) { return text.substr(text.find("if hl")); };
	check(body(Glass::build({.liquid_ = 255, .frost_ = 255, .is_on_ = true})) ==
		body(Glass::build({.liquid_ = 100, .frost_ = 100, .is_on_ = true})));
}

void test_scale() {
	check(Glass::parse_scale("") == 1.f && Glass::parse_scale("nonsense \"scale\":") == 1.f && Glass::parse_scale("\"scale\": -2") == 1.f);
	check(Glass::parse_scale(R"_([{"scale": 2.00, "x": 1}, {"scale": 1.25}])_") == 1.25f);
	check(Glass::parse_scale("\"scale\": 1000") == 4.f);
	// Twice the pixels, twice the bend: the same picture.
	check(Glass::build({.liquid_ = 100, .frost_ = 0, .is_on_ = true, .scale_ = 1.f}).contains("refraction_strength = 0.530"));
	check(Glass::build({.liquid_ = 100, .frost_ = 0, .is_on_ = true, .scale_ = 2.f}).contains("refraction_strength = 1.060"));
}

void test_apply() {
	const Glass::Look look{.liquid_ = 20, .frost_ = 30, .is_on_ = true};
	Glass::apply(look);
	check(read_file() == Glass::build(look));
	const auto time{filesystem::last_write_time(Glass::get_path())};
	Glass::apply(look); // the same look leaves the file alone
	check(filesystem::last_write_time(Glass::get_path()) == time);
	Glass::apply({});
	check(read_file() == Glass::build({}));
	check(Glass::probe() == Glass::State::NoPlugin);
}

}

int main() {
	string dir{(filesystem::temp_directory_path() / "angland-glass-XXXXXX").string()};
	if(!mkdtemp(dir.data()))
		return EXIT_FAILURE;
	setenv("HOME", dir.c_str(), 1);
	unsetenv("HYPRLAND_INSTANCE_SIGNATURE"); // never talk to a running compositor
	test_build();
	test_scale();
	test_apply();
	filesystem::remove_all(dir);
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
