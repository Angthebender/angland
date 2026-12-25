#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Finds out what a device is, from what it says about itself and from devices.txt.
namespace Devices {

/// @brief What a device looks like; every kind has an icon of its own.
enum class Kind : uint8_t {
	AirPods,
	AirPods3,
	AirPods4,
	AirPodsPro,
	AirPodsPro3,
	AirPodsMax,
	Earbuds,
	Headphones,
	Headset, // with a microphone in front of the mouth
	Speaker,
	Xbox,
	PlayStation,
	Gamepad,
	Keyboard,
	Mouse,
	MagicMouse,
	MagicTrackpad,
	Phone,
	IPhone,
	IPad,
	Drive,
	Other,
};

inline constexpr size_t k_kind_count{22};

/// @brief Names in devices.txt, in the config and of the icon files, in the order of Kind.
inline constexpr std::array<std::string_view, k_kind_count> k_kind_names{"airpods", "airpods-3", "airpods-4",
	"airpods-pro", "airpods-pro-3", "airpods-max", "earbuds", "headphones", "headset", "speaker", "xbox", "playstation", "gamepad",
	"keyboard", "mouse", "magic-mouse", "magic-trackpad", "phone", "iphone", "ipad", "drive", "device"};

[[nodiscard]] std::string_view get_name(Kind kind);

/// @brief Reads a name; nullopt if it is none.
[[nodiscard]] std::optional<Kind> find_kind(std::string_view name);

/// @brief Says what the kind is called where a device has no name: "USB Drive".
[[nodiscard]] std::string_view get_label(Kind kind);

/// @brief Who gave a device its vendor number.
enum class Authority : uint8_t {
	None, // it has no numbers
	Usb,
	Bluetooth,
};

/// @brief What a device says about itself.
struct Traits {
	Authority           authority_{};
	uint16_t            vendor_{};
	uint16_t            product_{};
	std::string         name_{};
	std::optional<Kind> reported_{}; // the type the system gives
};

/// @brief Reads a modalias, "usb:v054Cp09CCd0100" or "bluetooth:v004Cp200E", into the numbers of `traits`.
void read_modalias(std::string_view modalias, Traits& traits);

/// @brief Turns BlueZ's icon name into a kind; nullopt if it says nothing.
[[nodiscard]] std::optional<Kind> read_bluetooth_icon(std::string_view icon);

/// @brief Turns udev's interface list, ":030101:030000:", into a kind; nullopt if it says nothing.
[[nodiscard]] std::optional<Kind> read_usb_interfaces(std::string_view interfaces);

/// @brief Returns true for hubs and radios, which are part of the computer more than devices.
[[nodiscard]] bool is_infrastructure(std::string_view interfaces);

/// @brief The mappings of devices.txt. Files are added in order; what an earlier one says wins.
class Rules {
public:
	/// @brief Adds a file's text; returns the numbers of the lines that make no sense.
	std::vector<size_t> add(std::string_view text);

private:
	friend struct Identity identify(const Traits&, const Rules&, const std::map<std::string, Kind>&);

	struct Rule {
		Kind        kind_{};
		std::string name_{}; // shown instead of the device's own, if not empty
	};

	std::map<std::string, Rule>               by_id_{};
	std::vector<std::pair<std::string, Kind>> by_name_{}; // lower case parts of a name
};

struct Identity {
	Kind        kind_{Kind::Other};
	std::string name_{};
	std::string key_{}; // "usb:054c:09cc", "bt:004c:200e", or "name:..." for a device without numbers
};

/// @brief Decides what a device is: the user's choice, then its numbers, then the reported type, then its name.
/// A type is only a family, "audio" or "controller"; the name picks the member.
[[nodiscard]] Identity identify(const Traits& traits, const Rules& rules, const std::map<std::string, Kind>& chosen);

}
