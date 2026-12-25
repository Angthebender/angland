#include "app/activity.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>
#include <utility>

#include "app/API.hpp"
#include "app/settings.hpp"
#include "backend/app_info.hpp"
#include "backend/timer.hpp"
#include "config/config.hpp"
#include "graphics/renderer.hpp"
#include "utils/log.hpp"
#include "utils/memory.hpp"
#include "utils/worker.hpp"

using namespace std;
using namespace std::chrono;

namespace {

constexpr auto  k_second_look{400ms}; // the first tells memory only: CPU takes two to compare
constexpr auto  k_interval{2s};
constexpr float k_icon{24.f};

void (*listener)(){};
SysInfo::Activity                                        activity{};
unordered_map<string, ActivityMonitor::Look>             looks{};
shared_ptr<SysInfo::ActivityReader>                      reader{};
Timer::EventHandle                                       ticker{};
bool                                                     has_first{};
Utils::Worker                                            worker{};

string make_name(const string& program) {
	if(program.contains('.'))
		return program; // a script; as an app id the last part would be the name
	string name{AppInfo::get_name(program)};
	return name.empty() ? program : name;
}

void look() {
	ticker = {};
	vector<string> known{};
	for(const auto& [name, look] : looks)
		known.push_back(name);
	const int side{static_cast<int>(lround(k_icon * Renderer::get_text_scale()))};
	worker.post([reader = reader, known = std::move(known), side](const stop_token& token) mutable -> Utils::Worker::Finish {
		SysInfo::Activity                           now{reader->read()};
		vector<pair<string, ActivityMonitor::Look>> found{};
		for(const SysInfo::Program& p : now.programs_) {
			if(token.stop_requested())
				return {};
			if(ranges::contains(known, p.name_))
				continue;
			ActivityMonitor::Look look{.name_ = make_name(p.name_)};
			if(const string file{AppInfo::find_icon(p.name_)}; !file.empty())
				if(auto pixels{Image::load_square(file.c_str(), side)})
					look.icon_ = make_shared<const Image::Pixels>(std::move(*pixels));
			found.emplace_back(p.name_, std::move(look));
		}
		return [reader, now = std::move(now), found = std::move(found)]() mutable {
			if(!listener || reader != ::reader)
				return; // closed meanwhile, and perhaps opened again
			for(auto& [name, look] : found)
				looks.insert_or_assign(std::move(name), std::move(look));
			activity = std::move(now);
			ticker   = Api::push_event(exchange(has_first, true) ? duration_cast<microseconds>(k_interval) : k_second_look, look, 0.f);
			listener();
		};
	});
}

}

namespace ActivityMonitor {

void start(void (*arg_listener)()) {
	stop();
	listener = arg_listener;
	reader   = make_shared<SysInfo::ActivityReader>();
	look();
}

void stop() {
	listener  = nullptr;
	has_first = false;
	reader.reset();
	Api::cancel_event(ticker);
	ticker   = {};
	activity = {};
	Utils::release(looks);
}

const SysInfo::Activity& get_activity() {
	return activity;
}

const Look& get_look(const string& program) {
	static const Look k_none{};
	const auto        it{looks.find(program)};
	return it == looks.end() ? k_none : it->second;
}

void set_memory_in_bytes(bool is_in_bytes) {
	Settings::set_memory_in_bytes(is_in_bytes);
	worker.post([is_in_bytes](const stop_token&) -> Utils::Worker::Finish {
		if(!Config::change([is_in_bytes](Config::AnglandConfig& c) { c.memory_in_bytes = is_in_bytes; }))
			Log::logger(Log::LogLevel::Warning, "Activity: the unit could not be saved");
		return {};
	});
}

int get_fd() {
	return worker.get_fd();
}

void process() {
	worker.process();
}

}
