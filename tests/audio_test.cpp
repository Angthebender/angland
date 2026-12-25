#include <cstdio>

#include "backend/sysinfo/audio.hpp"

using SysInfo::AudioKind;
using SysInfo::AudioLabel;

namespace {

int failures{};

void check(std::string_view node, std::string_view description, bool is_input, const AudioLabel& want) {
	const AudioLabel got{SysInfo::describe_audio(node, description, is_input)};
	if(got == want)
		return;
	++failures;
	std::printf("FAIL \"%.*s\": \"%s\", \"%s\", %d\n", static_cast<int>(description.size()), description.data(), got.name_.c_str(),
		got.note_.c_str(), static_cast<int>(got.kind_));
}

}

int main() {
	check("alsa_output.usb-HP", "HyperX Cloud II Wireless Analog Stereo", false, {"HyperX Cloud II Wireless", "", AudioKind::Headphones});
	check("alsa_input.usb-HP", "HyperX Cloud II Wireless Mono", true, {"HyperX Cloud II Wireless", "", AudioKind::Microphone});
	check("alsa_output.pci-1", "HDA NVidia Digital Stereo (HDMI)", false, {"HDMI", "HDA NVidia", AudioKind::Display});
	check("alsa_output.pci-1", "HDA NVidia Digital Stereo (HDMI 2)", false, {"HDMI 2", "HDA NVidia", AudioKind::Display});
	check("alsa_output.pci-2", "Starship/Matisse HD Audio Controller Digital Stereo (IEC958)", false,
		{"Starship/Matisse HD Audio Controller", "Digital", AudioKind::Speaker});
	check("bluez_output.AA", "WH-1000XM4", false, {"WH-1000XM4", "", AudioKind::Headphones});
	check("bluez_output.BB", "JBL Flip 5", false, {"JBL Flip 5", "", AudioKind::Speaker});
	check("alsa_input.webcam", "Full HD webcam Analog Stereo", true, {"Full HD webcam", "", AudioKind::Microphone});
	check("rig-sink", "", false, {"rig-sink", "", AudioKind::Speaker});
	check("x", " Mono", false, {" Mono", "", AudioKind::Speaker});
	check("x", " Digital Stereo (HDMI )", false, {" Digital Stereo (HDMI )", "", AudioKind::Speaker}); // odd, but no crash
	if(failures == 0)
		std::puts("audio: ok");
	return failures == 0 ? 0 : 1;
}
