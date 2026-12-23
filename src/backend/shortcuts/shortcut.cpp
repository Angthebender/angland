#include "backend/shortcuts/shortcut.hpp"

#include <algorithm>
#include <format>
#include <ranges>
#include <utility>

#include <xkbcommon/xkbcommon.h>

#include <glaze/json/read.hpp>

#include "utils/log.hpp"

using namespace std;

namespace {

constexpr string_view k_mark{"Angland Settings: "};

struct ModifierName {
	string_view         name_{};
	Shortcuts::Modifier modifier_{};
};

// The first name of each is the one written back.
constexpr array k_modifiers{
	ModifierName{"SUPER", Shortcuts::Modifier::Super},
	ModifierName{"CTRL", Shortcuts::Modifier::Ctrl},
	ModifierName{"ALT", Shortcuts::Modifier::Alt},
	ModifierName{"SHIFT", Shortcuts::Modifier::Shift},
	ModifierName{"WIN", Shortcuts::Modifier::Super},
	ModifierName{"LOGO", Shortcuts::Modifier::Super},
	ModifierName{"MOD4", Shortcuts::Modifier::Super},
	ModifierName{"CONTROL", Shortcuts::Modifier::Ctrl},
	ModifierName{"MOD1", Shortcuts::Modifier::Alt},
};
constexpr size_t k_written_modifiers{4};

// Not the <cctype> ones: those depend on the locale and are undefined for bytes above 127.
constexpr char to_upper(char c) {
	return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
}

constexpr bool is_name_char(char c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

bool equals_caseless(string_view a, string_view b) {
	return ranges::equal(a, b, {}, to_upper, to_upper);
}

string_view trim(string_view text) {
	const auto first{text.find_first_not_of(" \t")};
	return first == string_view::npos ? string_view{} : text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

// Returns the usual spelling of a key name, or an empty string.
string to_key(string_view text) {
	if(text.empty() || !ranges::all_of(text, is_name_char))
		return {};
	const string       name{text};
	const xkb_keysym_t exact{xkb_keysym_from_name(name.c_str(), XKB_KEYSYM_NO_FLAGS)};
	const xkb_keysym_t symbol{
		exact != XKB_KEY_NoSymbol ? exact : xkb_keysym_from_name(name.c_str(), XKB_KEYSYM_CASE_INSENSITIVE)};
	array<char, 64> buffer{};
	const int       length{symbol == XKB_KEY_NoSymbol ? -1 : xkb_keysym_get_name(symbol, buffer.data(), buffer.size())};
	if(length <= 0 || static_cast<size_t>(length) >= buffer.size())
		return {};
	string key{buffer.data(), static_cast<size_t>(length)};
	// Symbols without a name come back as U20AC or 0x1234; Hyprland reads the first, nobody types the second.
	if(!ranges::all_of(key, is_name_char) || key.starts_with("0x"))
		return {};
	if(key.size() == 1)
		key[0] = to_upper(key[0]);
	return key;
}

}

namespace Shortcuts {

string_view get_command(Action action) {
	return k_commands[to_underlying(action)];
}

optional<Action> find_action(string_view command) {
	const auto* const it{ranges::find(k_commands, command)};
	if(it == k_commands.end())
		return nullopt;
	return static_cast<Action>(it - k_commands.begin());
}

expected<Chord, ChordError> parse_chord(string_view text) {
	if(text.size() > k_max_keys_length)
		return unexpected{ChordError::TooLong};
	text = trim(text);
	if(text.empty())
		return unexpected{ChordError::Empty};

	Chord chord{};
	for(size_t plus; (plus = text.find('+')) != string_view::npos; text.remove_prefix(plus + 1)) {
		const auto* const it{ranges::find_if(k_modifiers,
			[name = trim(text.substr(0, plus))](const ModifierName& m) { return equals_caseless(m.name_, name); })};
		if(it == k_modifiers.end())
			return unexpected{ChordError::UnknownModifier};
		chord.mods |= to_underlying(it->modifier_);
	}
	chord.key = to_key(trim(text));
	if(chord.key.empty())
		return unexpected{ChordError::UnknownKey};
	if((chord.mods & ~to_underlying(Modifier::Shift)) == 0)
		return unexpected{ChordError::NeedsModifier};
	return chord;
}

string to_string(const Chord& chord) {
	string text{};
	for(const ModifierName& m : k_modifiers | views::take(k_written_modifiers))
		if(chord.mods & to_underlying(m.modifier_))
			text.append(m.name_).append(" + ");
	return text + chord.key;
}

vector<Entry> read_entries(span<const Config::Shortcut> shortcuts) {
	vector<Entry> entries{};
	if(shortcuts.size() > k_max_entries)
		Log::logger(Log::LogLevel::Warning, "Shortcuts: only the first {} are used", k_max_entries);
	for(const auto& [i, shortcut] : shortcuts | views::take(k_max_entries) | views::enumerate) {
		// The text itself stays out of the log: it may be anything.
		const auto action{find_action(shortcut.action)};
		const auto chord{parse_chord(shortcut.keys)};
		if(!action || !chord) {
			if(chord || chord.error() != ChordError::Empty)
				Log::logger(Log::LogLevel::Warning, "Shortcuts: entry {} is not valid and is ignored", i + 1);
			continue;
		}
		if(ranges::find(entries, *chord, &Entry::chord) == entries.end())
			entries.push_back({.chord = *chord, .action = *action, .can_replace = shortcut.replace});
		else
			Log::logger(Log::LogLevel::Warning, "Shortcuts: entry {} repeats the keys {}", i + 1, to_string(*chord));
	}
	return entries;
}

optional<vector<Bind>> parse_binds(string_view json) {
	vector<Bind> binds{};
	if(glz::read<glz::opts{.null_terminated = false, .error_on_unknown_keys = false}>(binds, json))
		return nullopt;
	return binds;
}

string get_description(Action action) {
	return format("{}{}", k_mark, get_command(action));
}

optional<Action> get_action(const Bind& bind) {
	const string_view description{bind.description};
	return description.starts_with(k_mark) ? find_action(description.substr(k_mark.size())) : nullopt;
}

bool is_on(const Bind& bind, const Chord& chord) {
	return bind.modmask == chord.mods && equals_caseless(bind.key, chord.key);
}

Usage find_usage(span<const Bind> binds, const Chord& chord) {
	Usage usage{};
	for(const Bind& bind : binds) {
		if(!is_on(bind, chord) || get_action(bind))
			continue;
		if(!bind.submap.empty())
			usage.is_in_submap = true;
		else if(!usage.rival)
			usage.rival = &bind;
	}
	return usage;
}

Plan make_plan(span<const Entry> wanted, span<const Entry> known, span<const Bind> binds) {
	Plan plan{};
	const auto remove{[&](const Chord& chord) {
		if(ranges::find(plan.remove, chord) == plan.remove.end())
			plan.remove.push_back(chord);
	}};
	const auto find_ours{[&](const Entry& entry) {
		return ranges::count_if(binds, [&](const Bind& bind) {
			return bind.submap.empty() && is_on(bind, entry.chord) && get_action(bind) == entry.action;
		});
	}};
	const auto should_stay{[&](const Entry& entry) {
		return ranges::contains(known, pair{entry.chord, entry.action}, [](const Entry& e) { return pair{e.chord, e.action}; }) &&
			find_ours(entry) == 1 && !find_usage(binds, entry.chord).rival;
	}};

	for(const Bind& bind : binds) {
		const auto action{get_action(bind)};
		if(!action)
			continue;
		const auto it{ranges::find_if(wanted, [&](const Entry& e) { return e.action == *action && is_on(bind, e.chord); })};
		if(it != wanted.end() && should_stay(*it))
			continue;
		// Our binds were made from a chord, so the keys read back as one. If not, they are not ours to touch.
		if(bind.modmask < 0 || bind.modmask > UINT8_MAX || to_key(bind.key).empty())
			continue;
		const Chord chord{.mods = static_cast<uint8_t>(bind.modmask), .key = to_key(bind.key)};
		const Usage usage{find_usage(binds, chord)};
		if(usage.rival || usage.is_in_submap)
			plan.remove_own.push_back({.chord = chord, .action = *action});
		else
			remove(chord);
	}

	for(const Entry& entry : wanted) {
		if(should_stay(entry))
			continue;
		const Usage usage{find_usage(binds, entry.chord)};
		if(usage.rival) {
			// Unbinding takes every bind on the keys, so one in a submap would be lost without having been asked for.
			if(!entry.can_replace || usage.is_in_submap) {
				plan.conflicts.push_back(entry);
				continue;
			}
			remove(entry.chord);
		}
		plan.add.push_back(entry);
	}
	return plan;
}

string quote_shell(string_view text) {
	string out{"'"};
	for(const char c : text)
		c == '\'' ? out.append(R"('\'')") : out.append(1, c);
	return out + "'";
}

string quote_lua(string_view text) {
	string out{'"'};
	for(const char c : text) {
		if(is_name_char(c) || string_view{" /.:-+'"}.contains(c))
			out.push_back(c);
		else
			out.append(format("\\{:03}", static_cast<unsigned char>(c)));
	}
	return out + '"';
}

namespace {

string to_global(const Chord& chord) {
	return quote_lua(format("angland {}", to_string(chord)));
}

}

// The bind is also kept in a global of ours, so it can be taken back alone when someone else uses the keys too.
// One expression, so it is valid whether Hyprland runs the text as it is or puts a `return` before it.
string make_lua_bind(const Entry& entry, string_view program) {
	return format("eval rawset(_G, {}, hl.bind({}, hl.dsp.exec_cmd({}), {{ description = {} }}))",
		to_global(entry.chord),
		quote_lua(to_string(entry.chord)),
		quote_lua(format("{} {}", quote_shell(program), get_command(entry.action))),
		quote_lua(get_description(entry.action)));
}

string make_lua_unbind(const Chord& chord) {
	return format("eval hl.unbind({})", quote_lua(to_string(chord)));
}

string make_lua_unbind_own(const Entry& entry) {
	return format("eval rawget(_G, {}):unbind()", to_global(entry.chord));
}

namespace {

// "SUPER SHIFT,T"
string to_keyword(const Chord& chord) {
	string text{};
	for(const ModifierName& m : k_modifiers | views::take(k_written_modifiers))
		if(chord.mods & to_underlying(m.modifier_))
			text.append(text.empty() ? "" : " ").append(m.name_);
	return format("{},{}", text, chord.key);
}

}

optional<string> make_keyword_bind(const Entry& entry, string_view program) {
	if(!ranges::all_of(program, [](char c) { return is_name_char(c) || string_view{"/.-+"}.contains(c); }))
		return nullopt;
	return format("keyword bindd {},{},exec,{} {}",
		to_keyword(entry.chord),
		get_description(entry.action),
		program,
		get_command(entry.action));
}

string make_keyword_unbind(const Chord& chord) {
	return format("keyword unbind {}", to_keyword(chord));
}

}
