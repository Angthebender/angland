#include <cstdio>

#include "backend/sysinfo/audio.hpp"

using SysInfo::AudioKind;
using SysInfo::DeviceRole;
using SysInfo::AudioLabel;

namespace {

int failures{};

void check(std::string_view node, std::string_view description, DeviceRole role, const AudioLabel& want) {
	const AudioLabel got{SysInfo::describe_audio(node, description, role)};
	if(got == want)
		return;
	++failures;
	std::printf("FAIL \"%.*s\": \"%s\", \"%s\", %d\n", static_cast<int>(description.size()), description.data(), got.name_.c_str(),
		got.note_.c_str(), static_cast<int>(got.kind_));
}

}

int main() {
	check("alsa_output.usb-HP", "HyperX Cloud II Wireless Analog Stereo", DeviceRole::Output, {"HyperX Cloud II Wireless", "", AudioKind::Headphones});
	check("alsa_input.usb-HP", "HyperX Cloud II Wireless Mono", DeviceRole::Microphone, {"HyperX Cloud II Wireless", "", AudioKind::Microphone});
	check("alsa_output.pci-1", "HDA NVidia Digital Stereo (HDMI)", DeviceRole::Output, {"HDMI", "HDA NVidia", AudioKind::Display});
	check("alsa_output.pci-1", "HDA NVidia Digital Stereo (HDMI 2)", DeviceRole::Output, {"HDMI 2", "HDA NVidia", AudioKind::Display});
	check("alsa_output.pci-2", "Starship/Matisse HD Audio Controller Digital Stereo (IEC958)", DeviceRole::Output,
		{"Starship/Matisse HD Audio Controller", "Digital", AudioKind::Speaker});
	check("bluez_output.AA", "WH-1000XM4", DeviceRole::Output, {"WH-1000XM4", "", AudioKind::Headphones});
	check("bluez_output.BB", "JBL Flip 5", DeviceRole::Output, {"JBL Flip 5", "", AudioKind::Speaker});
	check("alsa_input.webcam", "Full HD webcam Analog Stereo", DeviceRole::Microphone, {"Full HD webcam", "", AudioKind::Microphone});
	check("v4l2_input.usb-1", "Full HD webcam (V4L2)", DeviceRole::Camera, {"Full HD webcam", "", AudioKind::Camera});
	check("rig-sink", "", DeviceRole::Output, {"rig-sink", "", AudioKind::Speaker});
	check("x", " Mono", DeviceRole::Output, {" Mono", "", AudioKind::Speaker});
	check("x", " Digital Stereo (HDMI )", DeviceRole::Output, {" Digital Stereo (HDMI )", "", AudioKind::Speaker}); // odd, but no crash
	if(failures == 0)
		std::puts("audio: ok");
	return failures == 0 ? 0 : 1;
}
