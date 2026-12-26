#include "app/launcher.hpp"

#include <atomic>
#include <chrono>
#include <cstring>
#include <optional>
#include <utility>

#include "app/control.hpp"
#include "utils/log.hpp"
#include "utils/memory.hpp"
#include "utils/worker.hpp"

using namespace std;

namespace {

Utils::Worker        worker{};
vector<Apps::App>    apps{};
vector<Launcher::Icon> icons{};
Apps::Uses           uses{};
bool                 is_loaded{};
int                  side{};
atomic<unsigned>     session{}; // answers of an earlier one are dropped
void (*listener)(){};

int64_t get_now() {
	return chrono::duration_cast<chrono::seconds>(chrono::system_clock::now().time_since_epoch()).count();
}

optional<Image::Pixels> load_icon(const string& icon, int size, const stop_token& token) {
	string path{Apps::find_icon(icon, size)};
	if(path.ends_with(".svg"))
		path = Apps::draw_svg(path, size, token);
	return path.empty() ? nullopt : Image::load_icon(path.c_str(), size);
}

}

namespace Launcher {

void open(int arg_side, void (*arg_listener)()) {
	close();
	side     = arg_side;
	listener = arg_listener;
	worker.post([id = session.load()](const stop_token& token) -> Utils::Worker::Finish {
		return [id, found = Apps::read_all(token), read = Apps::read_uses()]() mutable {
			if(id != session)
				return;
			apps      = std::move(found);
			uses      = std::move(read);
			icons.resize(apps.size());
			is_loaded = true;
			listener();
		};
	});
}

void close() {
	++session;
	listener = nullptr;
	Utils::release(apps);
	Utils::release(icons);
	uses.clear();
	is_loaded = false;
}

bool is_ready() {
	return is_loaded;
}

span<const Apps::App> get_apps() {
	return apps;
}

const Icon& get_icon(size_t index) {
	return icons[index];
}

void want_icon(size_t index) {
	if(exchange(icons[index].is_asked_, true))
		return;
	worker.post([icon = apps[index].icon_, size = side, index, id = session.load()](const stop_token& token) -> Utils::Worker::Finish {
		if(id != session)
			return {}; // the page was closed before its turn
		return [index, id, pixels = load_icon(icon, size, token)]() mutable {
			if(id != session)
				return;
			icons[index].is_missing_ = !pixels;
			if(pixels)
				icons[index].pixels_ = std::move(*pixels);
			listener();
		};
	});
}

vector<size_t> find(string_view query) {
	return Apps::find(apps, uses, get_now(), query);
}

bool start(size_t index) {
	const Apps::App& app{apps[index]};
	vector<string>   words{};
	if(app.needs_terminal_) {
		words = Apps::find_terminal();
		if(words.empty()) {
			Log::logger(Log::LogLevel::Warning, "Launcher: \"{}\" needs a terminal, and there is none", app.name_);
			return false;
		}
	}
	words.insert(words.end(), app.command_.begin(), app.command_.end());
	if(const int error{Control::launch(std::move(words), app.folder_)}; error != 0) {
		Log::logger(Log::LogLevel::Warning, "Launcher: cannot start \"{}\": {}", app.name_, strerror(error));
		return false;
	}
	Apps::add_use(uses, app.id_, get_now());
	worker.post([copy = uses](const stop_token&) -> Utils::Worker::Finish {
		if(!Apps::write_uses(copy))
			Log::logger(Log::LogLevel::Warning, "Launcher: what was used could not be saved");
		return {};
	});
	return true;
}

bool copy(const string& text) {
	return Control::launch({"wl-copy", "--", text}, {}) == 0;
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
