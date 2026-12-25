#include "app/plugins.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <memory>
#include <utility>

#include "app/island.hpp"
#include "backend/plugins/runner.hpp"
#include "config/config.hpp"
#include "utils/worker.hpp"

using namespace std;
using Clock = Plugin::Runner::Clock;

namespace {

vector<unique_ptr<Plugin::Runner>> runners{};
vector<int>                        clicks{}; // pidfds of what clicks started
unsigned                           version{}; // of the config that was asked for last
Utils::Worker                      worker{};
void (*on_change)(){};
void (*on_layout)(){};

bool is_in(const Config::PluginPlace& p, Plugins::Place place) {
	switch(place) {
		case Plugins::Place::Glance: return p.glance;
		case Plugins::Place::Pill: return p.pill;
		case Plugins::Place::Tools: return p.tools;
	}
	return false;
}

Plugin::Runner* find(string_view id) {
	const auto it{ranges::find(runners, id, [](const auto& r) -> string_view { return r->get_manifest().id_; })};
	return it == runners.end() ? nullptr : it->get();
}

string get_icon(const Plugin::Manifest& manifest) {
	if(manifest.icon_.empty() || manifest.icon_.starts_with('/'))
		return manifest.icon_;
	return format("{}/glyph-icons/{}.png", ANGLAND_RESOURCE_DIR, manifest.icon_);
}

void take(vector<Plugin::Manifest> wanted) {
	// What stays the same goes on, with what it shows.
	erase_if(runners, [&](const auto& r) { return !ranges::contains(wanted, r->get_manifest()); });
	for(Plugin::Manifest& manifest : wanted)
		if(!find(manifest.id_))
			runners.push_back(make_unique<Plugin::Runner>(std::move(manifest)));
	on_layout();
}

}

namespace Plugins {

void init(void (*arg_on_change)(), void (*arg_on_layout)()) {
	on_change = arg_on_change;
	on_layout = arg_on_layout;
	apply_config();
}

void shutdown() {
	worker.stop();
	runners.clear();
	for(const int fd : exchange(clicks, {}))
		Plugin::clear_away(fd);
}

void apply_config() {
	vector<string> ids{};
	for(const Config::PluginPlace& p : Config::get_config().plugins)
		if((p.glance || p.pill || p.tools) && Plugin::is_valid_id(p.id) && !ranges::contains(ids, p.id))
			ids.push_back(p.id);
	++version;
	if(ids.empty() && runners.empty())
		return;
	worker.post([ids = std::move(ids), asked = version](const stop_token&) -> Utils::Worker::Finish {
		vector<Plugin::Manifest> found{};
		for(const string& id : ids)
			for(const filesystem::path& folder : {Plugin::get_user_folder(), filesystem::path{ANGLAND_RESOURCE_DIR} / "plugins"})
				if(auto manifest{Plugin::read_manifest(folder / id)}) {
					found.push_back(std::move(*manifest));
					break;
				}
		return [asked, found = std::move(found)]() mutable {
			if(asked == version)
				take(std::move(found));
		};
	});
}

vector<Entry> get_entries(Place place) {
	vector<Entry> out{};
	for(const Config::PluginPlace& p : Config::get_config().plugins)
		if(const Plugin::Runner* const r{is_in(p, place) ? find(p.id) : nullptr}; r && !ranges::contains(out, p.id, &Entry::id_))
			out.push_back({.id_ = p.id, .icon_ = get_icon(r->get_manifest()), .reading_ = r->get_reading()});
	return out;
}

void click(string_view id) {
	const Plugin::Runner* const r{find(id)};
	if(!r || r->get_manifest().click_.empty())
		return;
	if(const int fd{Plugin::launch(r->get_manifest().click_, r->get_manifest().folder_)}; fd != -1)
		clicks.push_back(fd);
}

void append_poll_fds(vector<pollfd>& out) {
	if(worker.get_fd() != -1)
		out.push_back({.fd = worker.get_fd(), .events = POLLIN, .revents = 0});
	for(const int fd : clicks)
		out.push_back({.fd = fd, .events = POLLIN, .revents = 0});
	for(const auto& r : runners)
		r->append_poll_fds(out);
}

optional<Clock::time_point> get_next_deadline() {
	optional<Clock::time_point> out{};
	for(const auto& r : runners)
		if(const auto deadline{r->get_deadline()}; deadline && (!out || *deadline < *out))
			out = deadline;
	// Nobody sees a hidden island, so it starts nothing; what runs already is still looked after, a second later at most.
	if(out && Island::get_island().is_hidden_)
		out = max(*out, Clock::now() + chrono::seconds{1});
	return out;
}

void process() {
	if(worker.get_fd() != -1)
		worker.process();
	erase_if(clicks, [](int fd) {
		pollfd p{.fd = fd, .events = POLLIN, .revents = 0};
		if(poll(&p, 1, 0) <= 0)
			return false;
		Plugin::clear_away(fd);
		return true;
	});
	const auto now{Clock::now()};
	bool       has_changed{};
	for(const auto& r : runners)
		has_changed |= r->process(now, !Island::get_island().is_hidden_);
	if(has_changed)
		on_change();
}

}
