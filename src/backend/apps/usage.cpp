#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>

#include "backend/apps/apps.hpp"

using namespace std;
namespace Fs = std::filesystem;

namespace {

constexpr double k_half_life{14. * 24. * 3600.};
constexpr double k_forgotten{.02};

string get_path() {
	if(const char* const own{getenv("XDG_STATE_HOME")}; own && *own == '/')
		return format("{}/angland/apps.json", own);
	const char* const home{getenv("HOME")};
	return home && *home == '/' ? format("{}/.local/state/angland/apps.json", home) : string{};
}

}

namespace Apps {

double Use::get_weight(int64_t now) const {
	return score * exp2(-static_cast<double>(max<int64_t>(now - last, 0)) / k_half_life);
}

Uses read_uses() {
	ifstream     in{get_path()};
	const string text{istreambuf_iterator<char>{in}, {}};
	Uses         out{};
	if(text.empty() || glz::read<glz::opts{.error_on_unknown_keys = false}>(out, text))
		return {}; // only a matter of order
	return out;
}

void add_use(Uses& uses, const string& id, int64_t now) {
	Use& use{uses[id]};
	use = {.score = use.get_weight(now) + 1., .last = now};
	erase_if(uses, [now](const auto& entry) { return entry.second.get_weight(now) < k_forgotten; });
}

bool write_uses(const Uses& uses) {
	const string path{get_path()};
	string       text{};
	if(path.empty() || glz::write_json(uses, text))
		return false;
	error_code ec{};
	Fs::create_directories(Fs::path{path}.parent_path(), ec);
	const string temp{format("{}.{}", path, getpid())};
	const int    file{open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600)};
	if(file == -1)
		return false;
	const bool is_written{write(file, text.data(), text.size()) == static_cast<ssize_t>(text.size())};
	if(close(file) == 0 && is_written && rename(temp.c_str(), path.c_str()) == 0)
		return true;
	unlink(temp.c_str());
	return false;
}

}
