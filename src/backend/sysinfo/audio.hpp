#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace SysInfo {

/// @brief What a sound device looks like in a list.
enum class AudioKind : uint8_t {
	Speaker,
	Headphones,
	Display,
	Microphone,
	Camera,
};

/// @brief What a device is for; each has a default of its own.
enum class DeviceRole : uint8_t {
	Output,
	Microphone,
	Camera,
};

/// @brief What people call a sound device: "HyperX Cloud II Wireless", or "HDMI" with the note "HDA NVidia".
struct AudioLabel {
	std::string name_{};
	std::string note_{};
	AudioKind   kind_{};
	/// @brief Compares all fields.
	bool operator==(const AudioLabel&) const = default;
};

/// @brief One output, microphone or camera.
struct AudioDevice {
	uint32_t    id_{};
	std::string node_{}; // PipeWire's name, "alsa_output.usb-..."
	AudioLabel  label_{};
	DeviceRole  role_{};
	bool        is_default_{};
	/// @brief Compares all fields.
	bool operator==(const AudioDevice&) const = default;
};

/// @brief Makes a label out of a node's name and its description, "HDA NVidia Digital Stereo (HDMI)".
[[nodiscard]] AudioLabel describe_audio(std::string_view node, std::string_view description, DeviceRole role);

}
