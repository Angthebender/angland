#include "backend/devices/identify.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <ranges>

using namespace std;

namespace Devices {

namespace {

constexpr array<string_view, k_kind_count> k_labels{"AirPods", "AirPods 3", "AirPods 4", "AirPods Pro",
	"AirPods Pro 3", "AirPods Max", "Earbuds", "Headphones", "Headset", "Speaker", "Xbox Controller", "PlayStation Controller",
	"Controller", "Keyboard", "Mouse", "Magic Mouse", "Magic Trackpad", "Phone", "iPhone", "iPad", "USB Drive", "Device"};

constexpr size_t k_max_name{60};

string to_lower(string_view text) {
	string out{text};
	ranges::transform(out, out.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
	return out;
}

string_view trim(string_view text) {
	const auto first{text.find_first_not_of(" \t\r")};
	return first == string_view::npos ? string_view{} : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

// One line without control characters, cut on a UTF-8 boundary.
string clean(string_view name) {
	string out{};
	for(const char c : trim(name))
		if(static_cast<unsigned char>(c) >= ' ' && c != 0x7f)
			out += c;
	if(out.size() <= k_max_name)
		return out;
	size_t size{k_max_name};
	while(size > 0 && (static_cast<unsigned char>(out[size]) & 0xc0) == 0x80)
		--size;
	out.resize(size);
	return out;
}

optional<uint16_t> read_hex(string_view text) {
	uint16_t value{};
	const auto [end, error]{from_chars(text.data(), text.data() + text.size(), value, 16)};
	return error == errc{} && end == text.data() + text.size() && text.size() == 4 ? optional{value} : nullopt;
}

int family_of(Kind kind) {
	if(kind <= Kind::Speaker)
		return 0;
	if(kind <= Kind::Gamepad)
		return 1;
	if(kind >= Kind::Mouse && kind <= Kind::MagicTrackpad)
		return 2;
	if(kind >= Kind::Phone && kind <= Kind::IPad)
		return 3;
	return 4 + static_cast<int>(kind);
}

string make_id(Authority authority, uint16_t vendor, uint16_t product) {
	return format("{}:{:04x}:{:04x}", authority == Authority::Usb ? "usb" : "bt", vendor, product);
}

}

string_view get_name(Kind kind) {
	return k_kind_names[static_cast<size_t>(kind)];
}

optional<Kind> find_kind(string_view name) {
	const auto it{ranges::find(k_kind_names, name)};
	return it == k_kind_names.end() ? nullopt : optional{static_cast<Kind>(it - k_kind_names.begin())};
}

string_view get_label(Kind kind) {
	return k_labels[static_cast<size_t>(kind)];
}

void read_modalias(string_view modalias, Traits& traits) {
	const Authority authority{modalias.starts_with("usb:v") ? Authority::Usb
			: modalias.starts_with("bluetooth:v")           ? Authority::Bluetooth
															: Authority::None};
	if(authority == Authority::None)
		return;
	modalias.remove_prefix(modalias.find(':') + 2);
	if(modalias.size() < 9 || modalias[4] != 'p')
		return;
	const auto vendor{read_hex(modalias.substr(0, 4))};
	const auto product{read_hex(modalias.substr(5, 4))};
	if(!vendor || !product)
		return;
	traits.authority_ = authority;
	traits.vendor_    = *vendor;
	traits.product_   = *product;
}

optional<Kind> read_bluetooth_icon(string_view icon) {
	constexpr array<pair<string_view, Kind>, 8> k_icons{{
		{"audio-headset", Kind::Headset},
		{"audio-headphones", Kind::Headphones},
		{"audio-card", Kind::Speaker},
		{"audio-speakers", Kind::Speaker},
		{"input-gaming", Kind::Gamepad},
		{"input-keyboard", Kind::Keyboard},
		{"input-mouse", Kind::Mouse},
		{"phone", Kind::Phone},
	}};
	const auto it{ranges::find(k_icons, icon, &pair<string_view, Kind>::first)};
	return it == k_icons.end() ? nullopt : optional{it->second};
}

optional<Kind> read_usb_interfaces(string_view interfaces) {
	// The first one that says something: a gaming mouse has a keyboard behind it, and the other way round.
	for(const auto part : interfaces | views::split(':')) {
		const string_view code{part};
		if(code == "030101")
			return Kind::Keyboard;
		if(code == "030102")
			return Kind::Mouse;
		if(code.starts_with("0601")) // how a phone hands out its pictures
			return Kind::Phone;
		if(code.starts_with("08"))
			return Kind::Drive;
		if(code.starts_with("ff5d") || code.starts_with("ff47")) // how Xbox controllers and their copies talk
			return Kind::Gamepad;
	}
	return {};
}

bool is_infrastructure(string_view interfaces) {
	bool has_any{};
	for(const auto part : interfaces | views::split(':')) {
		const string_view code{part};
		if(code.empty())
			continue;
		has_any = true;
		if(!code.starts_with("09") && !code.starts_with("e0") && !code.starts_with("11"))
			return false;
	}
	return has_any;
}

vector<size_t> Rules::add(string_view text) {
	vector<size_t> bad{};
	size_t         number{};
	for(const auto part : text | views::split('\n')) {
		++number;
		string_view line{part};
		line = trim(line.substr(0, line.find('#')));
		if(line.empty())
			continue;
		const auto equals{line.find('=')};
		const auto space{line.find(' ')};
		if(equals == string_view::npos || space > equals) {
			bad.push_back(number);
			continue;
		}
		const string_view type{line.substr(0, space)};
		const string_view what{trim(line.substr(space, equals - space))};
		const string_view value{trim(line.substr(equals + 1))};
		const auto        comma{value.find(',')};
		const auto        kind{find_kind(trim(value.substr(0, comma)))};
		if(!kind || what.empty()) {
			bad.push_back(number);
			continue;
		}
		if(type == "name") {
			by_name_.emplace_back(to_lower(what), *kind);
			continue;
		}
		const auto vendor{read_hex(what.substr(0, min<size_t>(4, what.size())))};
		const auto product{what.size() == 9 && what[4] == ':' ? read_hex(what.substr(5)) : nullopt};
		if((type != "usb" && type != "bt") || !vendor || !product) {
			bad.push_back(number);
			continue;
		}
		by_id_.try_emplace(make_id(type == "usb" ? Authority::Usb : Authority::Bluetooth, *vendor, *product),
			Rule{.kind_ = *kind, .name_ = comma == string_view::npos ? string{} : clean(value.substr(comma + 1))});
	}
	return bad;
}

Identity identify(const Traits& traits, const Rules& rules, const map<string, Kind>& chosen) {
	Identity     out{.kind_ = traits.reported_.value_or(Kind::Other), .name_ = clean(traits.name_), .key_ = {}};
	const string lower{to_lower(out.name_)};
	out.key_ = traits.authority_ == Authority::None ? "name:" + lower
													: make_id(traits.authority_, traits.vendor_, traits.product_);

	if(const auto rule{rules.by_id_.find(out.key_)}; rule != rules.by_id_.end()) {
		out.kind_ = rule->second.kind_;
		if(!rule->second.name_.empty())
			out.name_ = rule->second.name_;
	} else {
		const auto match{ranges::find_if(rules.by_name_, [&](const auto& r) { return lower.contains(r.first); })};
		if(match != rules.by_name_.end() &&
			(!traits.reported_ || family_of(match->second) == family_of(*traits.reported_)))
			out.kind_ = match->second;
	}
	if(const auto choice{chosen.find(out.key_)}; choice != chosen.end())
		out.kind_ = choice->second;
	if(out.name_.empty())
		out.name_ = get_label(out.kind_);
	return out;
}

}
