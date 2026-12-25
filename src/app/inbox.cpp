#include "app/inbox.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "utils/memory.hpp"

using namespace std;

namespace {

constexpr size_t k_max_entries{50};

vector<Inbox::Entry> entries{};
void (*listener)(){};

void tell() {
	if(listener)
		listener();
}

}

namespace Inbox {

void set_listener(void (*arg_listener)()) {
	listener = arg_listener;
}

void add(const Notifications::Message& message) {
	erase_if(entries, [&](const Entry& e) {
		return e.id_ == message.id_ || (!message.tag_.empty() && e.tag_ == message.tag_ && e.app_ == message.app_);
	});
	if(entries.size() == k_max_entries)
		entries.pop_back();
	entries.insert(entries.begin(),
		Entry{.id_   = message.id_,
			.app_     = message.app_,
			.app_id_  = message.app_id_,
			.tag_     = message.tag_,
			.title_   = message.title_,
			.body_    = message.body_,
			.time_    = chrono::system_clock::now(),
			.picture_ = {}});
	tell();
}

void set_picture(uint32_t id, shared_ptr<const Image::Pixels> picture) {
	const auto it{ranges::find(entries, id, &Entry::id_)};
	if(it == entries.end())
		return;
	it->picture_ = std::move(picture);
	tell();
}

shared_ptr<const Image::Pixels> find_picture(uint32_t id) {
	const auto it{ranges::find(entries, id, &Entry::id_)};
	return it == entries.end() ? nullptr : it->picture_;
}

void remove(uint32_t id) {
	if(erase_if(entries, [id](const Entry& e) { return e.id_ == id; }) > 0)
		tell();
}

void clear() {
	if(entries.empty())
		return;
	Utils::release(entries);
	tell();
}

span<const Entry> get_entries() {
	return entries;
}

}
