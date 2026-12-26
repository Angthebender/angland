#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "config/config.hpp"

// What a shortcut is, and which binds Hyprland has. No sockets here: the island, the settings window and the tests
// share it.
namespace Shortcuts {

/// @brief What a shortcut can do. Each action runs the `angland` command of the same name.
enum class Action : uint8_t {
	Music,
	Timer,
	Stopwatch,
	Controls,
	Calendar,
	Weather,
	Wallpaper,
	Tools,
	Wifi,
	Bluetooth,
	Sound,
	Inbox,
	Activity,
	Glance,
	Toggle,
	Mic,
	Settings,
	Power,
	Blackout,
	Apps,
};

/// @brief Command names, in the order of Action. To add an action, add it to both.
inline constexpr std::array<std::string_view, 20> k_commands{
	"music", "timer", "stopwatch", "controls", "calendar", "weather", "wallpaper", "tools", "wifi", "bluetooth", "sound", "inbox", "activity", "glance", "toggle", "mic",
	"settings", "power", "blackout", "apps"};

/// @brief Most entries read from the config, and the longest text of one; anything past them is ignored.
inline constexpr std::size_t k_max_entries{32};
inline constexpr std::size_t k_max_keys_length{64};

[[nodiscard]] std::string_view get_command(Action action);
[[nodiscard]] std::optional<Action> find_action(std::string_view command);

/// @brief Modifier bits as Hyprland numbers them in `modmask`.
enum class Modifier : uint8_t {
	Shift = 1,
	Ctrl  = 4,
	Alt   = 8,
	Super = 64,
};

/// @brief A key with its modifiers. The key is an XKB name in its usual spelling; a single letter is upper case.
struct Chord {
	uint8_t     mods{};
	std::string key{};

	bool operator==(const Chord&) const = default;
};

enum class ChordError : uint8_t {
	Empty,
	TooLong,
	UnknownModifier,
	UnknownKey,    // not an XKB key name, or characters no key name has
	NeedsModifier, // Shift alone does not count: the key would be lost for typing
};

/// @brief Parses "SUPER + SHIFT + T". Whatever it returns holds only letters, digits and underscores.
[[nodiscard]] std::expected<Chord, ChordError> parse_chord(std::string_view text);

/// @brief Writes a chord the way parse_chord() and Hyprland read it.
[[nodiscard]] std::string to_string(const Chord& chord);

/// @brief A config entry that passed every check.
struct Entry {
	Chord  chord{};
	Action action{};
	bool   can_replace{};

	bool operator==(const Entry&) const = default;
};

/// @brief Checks the entries of the config. Broken ones and keys that an earlier entry has are left out.
[[nodiscard]] std::vector<Entry> read_entries(std::span<const Config::Shortcut> shortcuts);

/// @brief A key bind as Hyprland's `j/binds` lists it.
struct Bind {
	int         modmask{};
	std::string submap{};
	std::string key{};
	std::string description{};
};

/// @brief Reads the reply to `j/binds`; nullopt if it is not a list of binds.
[[nodiscard]] std::optional<std::vector<Bind>> parse_binds(std::string_view json);

/// @brief Returns the description that marks a bind as ours.
[[nodiscard]] std::string get_description(Action action);

/// @brief Returns the action of a bind made by an island, this one or one that crashed; nullopt for a foreign bind.
[[nodiscard]] std::optional<Action> get_action(const Bind& bind);

/// @brief Returns true if the bind is on these keys, in any submap.
[[nodiscard]] bool is_on(const Bind& bind, const Chord& chord);

/// @brief Who else uses the keys of a shortcut.
struct Usage {
	const Bind* rival{};         // a foreign bind that would fire together with ours
	bool        is_in_submap{};  // a foreign bind on the same keys in some submap; unbinding the keys would take it too
};

[[nodiscard]] Usage find_usage(std::span<const Bind> binds, const Chord& chord);

/// @brief What has to change in Hyprland to get from `binds` to `wanted`.
struct Plan {
	std::vector<Chord> remove{};    // unbind these keys; nobody else loses anything, except where Replace was chosen
	std::vector<Entry> remove_own{}; // ours, on keys someone else uses too: only that one bind may go
	std::vector<Entry> add{};
	std::vector<Entry> conflicts{};
};

/// @param known Binds this process made. Others of ours are leftovers and are made again with the right command.
[[nodiscard]] Plan make_plan(std::span<const Entry> wanted, std::span<const Entry> known, std::span<const Bind> binds);

/// @brief Quotes text as one word for sh.
[[nodiscard]] std::string quote_shell(std::string_view text);

/// @brief Quotes any bytes as a Lua string that holds only harmless characters.
[[nodiscard]] std::string quote_lua(std::string_view text);

/// @brief Requests for Hyprland's socket; `program` is the island's absolute path.
[[nodiscard]] std::string make_lua_bind(const Entry& entry, std::string_view program);
[[nodiscard]] std::string make_lua_unbind(const Chord& chord);
[[nodiscard]] std::string make_lua_unbind_own(const Entry& entry);

/// @brief The same for a hyprland.conf. nullopt if the path holds characters that file format gives a meaning.
[[nodiscard]] std::optional<std::string> make_keyword_bind(const Entry& entry, std::string_view program);
[[nodiscard]] std::string make_keyword_unbind(const Chord& chord);

}
