#include "backend/notifications/message.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <utility>

using namespace std;

namespace {

constexpr array<string_view, 7> k_tags{"b", "i", "u", "a", "img", "br", "p"};

constexpr array<pair<string_view, string_view>, 6> k_entities{{
	{"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"}, {"nbsp", " "},
}};

string to_lower(string_view text) {
	string out{text};
	ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	return out;
}

// Only what the specification knows as markup: "a < b" and "<3" are text.
size_t get_tag_length(string_view text) {
	const size_t end{text.find('>')};
	if(end == string_view::npos)
		return 0;
	string_view name{text.substr(1, end - 1)};
	if(name.starts_with('/'))
		name.remove_prefix(1);
	name = name.substr(0, name.find_first_of(" /\t\n"));
	return ranges::contains(k_tags, to_lower(name)) ? end + 1 : 0;
}

void append_code_point(string& out, uint32_t code) {
	if(code < 0x20 || code > 0x10ffff || (code >= 0xd800 && code < 0xe000))
		return;
	if(code < 0x80) {
		out += static_cast<char>(code);
		return;
	}
	constexpr array<uint32_t, 3> k_leads{0xc0, 0xe0, 0xf0};
	const int                    more{code < 0x800 ? 1 : code < 0x10000 ? 2 : 3};
	out += static_cast<char>(k_leads[static_cast<size_t>(more - 1)] | code >> (6 * more));
	for(int i{more - 1}; i >= 0; --i)
		out += static_cast<char>(0x80 | (code >> (6 * i) & 0x3f));
}

// Returns how much of the text the entity takes, 0 if it is none.
size_t read_entity(string_view text, string& out) {
	constexpr size_t k_longest{10};
	const size_t     end{text.substr(0, k_longest).find(';')};
	if(end == string_view::npos)
		return 0;
	string_view name{text.substr(1, end - 1)};
	if(const auto* const it{ranges::find(k_entities, name, &pair<string_view, string_view>::first)}; it != k_entities.end()) {
		out += it->second;
		return end + 1;
	}
	if(!name.starts_with('#'))
		return 0;
	name.remove_prefix(1);
	const bool is_hex{name.starts_with('x') || name.starts_with('X')};
	if(is_hex)
		name.remove_prefix(1);
	uint32_t   code{};
	const auto [last, error]{from_chars(name.data(), name.data() + name.size(), code, is_hex ? 16 : 10)};
	if(error != errc{} || last != name.data() + name.size())
		return 0;
	append_code_point(out, code);
	return end + 1;
}

void cut(string& text, size_t max_size) {
	if(text.size() <= max_size)
		return;
	size_t size{max_size};
	while(size > 0 && (static_cast<unsigned char>(text[size]) & 0xc0) == 0x80)
		--size;
	text.resize(size);
	text += "…";
}

// "org.telegram.desktop" and "Telegram Desktop" both become "telegramdesktop" or a part of it.
string to_key(string_view name) {
	string out{};
	for(const char c : to_lower(name))
		if(isalnum(static_cast<unsigned char>(c)) || (static_cast<unsigned char>(c) & 0x80))
			out += c;
	return out;
}

string_view get_last_part(string_view id) {
	const size_t dot{id.rfind('.')};
	return dot == string_view::npos || dot + 1 == id.size() ? id : id.substr(dot + 1);
}

}

namespace Notifications {

string to_plain_text(string_view text, size_t max_size) {
	string out{};
	// Nothing past this can be seen; a huge text does not get to keep us busy.
	text = text.substr(0, max_size * 8);
	for(size_t i{}; i < text.size();) {
		if(text[i] == '<')
			if(const size_t length{get_tag_length(text.substr(i))}; length > 0) {
				if(to_lower(text.substr(i, 3)) == "<br" || to_lower(text.substr(i, 2)) == "<p")
					out += ' ';
				i += length;
				continue;
			}
		if(text[i] == '&')
			if(const size_t length{read_entity(text.substr(i), out)}; length > 0) {
				i += length;
				continue;
			}
		out += text[i++];
	}
	string plain{};
	for(const char c : out) {
		const auto u{static_cast<unsigned char>(c)};
		if(u > ' ' && u != 0x7f)
			plain += c;
		else if(!plain.empty() && plain.back() != ' ')
			plain += ' ';
	}
	if(plain.ends_with(' '))
		plain.pop_back();
	cut(plain, max_size);
	return plain;
}

string to_path(string_view address) {
	constexpr string_view k_scheme{"file://"};
	if(address.size() > k_max_path)
		return {};
	if(!address.starts_with(k_scheme))
		return string{address};
	address.remove_prefix(k_scheme.size());
	string out{};
	for(size_t i{}; i < address.size(); ++i) {
		unsigned value{};
		if(address[i] == '%' && i + 2 < address.size() &&
			from_chars(address.data() + i + 1, address.data() + i + 3, value, 16).ptr == address.data() + i + 3 && value != 0) {
			out += static_cast<char>(value);
			i += 2;
		} else {
			out += address[i];
		}
	}
	return out;
}

bool is_sound(const Picture& p, int bits) {
	if(bits != 8 || (p.channels_ != 3 && p.channels_ != 4) || p.width_ <= 0 || p.height_ <= 0 || p.width_ > k_max_picture ||
		p.height_ > k_max_picture || p.stride_ < p.width_ * p.channels_ || p.stride_ > k_max_picture * 8)
		return false;
	// The last row may end without its padding.
	const size_t needed{static_cast<size_t>(p.stride_) * static_cast<size_t>(p.height_ - 1) +
		static_cast<size_t>(p.width_) * static_cast<size_t>(p.channels_)};
	return p.data_.size() >= needed;
}

bool is_same_app(string_view window_class, string_view app_id, string_view app_name) {
	constexpr string_view k_suffix{".desktop"};
	if(app_id.ends_with(k_suffix))
		app_id.remove_suffix(k_suffix.size());
	const string window{to_key(window_class)};
	const string window_end{to_key(get_last_part(window_class))};
	if(window.empty())
		return false;
	for(const string_view name : {app_id, get_last_part(app_id), app_name}) {
		const string key{to_key(name)};
		if(!key.empty() && (key == window || key == window_end))
			return true;
	}
	return false;
}

bool is_replacement(const Message& old, const Message& next) {
	return old.id_ == next.id_ || (!next.tag_.empty() && old.tag_ == next.tag_);
}

optional<uint32_t> Queue::push(Message message, Clock::time_point now) {
	for(Waiting& w : waiting_)
		if(is_replacement(w.message_, message)) {
			const uint32_t old{w.message_.id_};
			const bool     is_other{old != message.id_};
			w = {.message_ = std::move(message), .since_ = now};
			return is_other ? optional{old} : nullopt;
		}
	waiting_.push_back({.message_ = std::move(message), .since_ = now});
	if(waiting_.size() <= k_max)
		return nullopt;
	// The oldest one that can go; if all are critical, the oldest of them.
	auto it{ranges::find_if(waiting_, [](const Waiting& w) { return w.message_.urgency_ != Urgency::Critical; })};
	if(it == waiting_.end())
		it = waiting_.begin();
	const uint32_t id{it->message_.id_};
	waiting_.erase(it);
	return id;
}

optional<Message> Queue::pop() {
	if(waiting_.empty())
		return nullopt;
	auto it{ranges::find_if(waiting_, [](const Waiting& w) { return w.message_.urgency_ == Urgency::Critical; })};
	if(it == waiting_.end())
		it = waiting_.begin();
	Message message{std::move(it->message_)};
	waiting_.erase(it);
	return message;
}

vector<uint32_t> Queue::take_if(const function<bool(const Waiting&)>& is_wanted) {
	vector<uint32_t> ids{};
	erase_if(waiting_, [&](const Waiting& w) {
		if(!is_wanted(w))
			return false;
		ids.push_back(w.message_.id_);
		return true;
	});
	return ids;
}

bool Queue::remove(uint32_t id) {
	return !take_if([id](const Waiting& w) { return w.message_.id_ == id; }).empty();
}

vector<uint32_t> Queue::drop_old(Clock::time_point now) {
	return take_if([now](const Waiting& w) { return w.message_.urgency_ != Urgency::Critical && now - w.since_ > k_news; });
}

vector<uint32_t> Queue::clear() {
	return take_if([](const Waiting&) { return true; });
}

}
