#include "backend/sysinfo/audio.hpp"

#include <algorithm>
#include <array>
#include <format>

using namespace std;

namespace {

struct Profile {
	string_view tail_{}; // what the profile adds to the card's name
	string_view note_{};
};

// Longest first where one ends like another.
constexpr array k_profiles{
	Profile{" Digital Stereo (IEC958)", "Digital"},
	Profile{" Digital Surround 5.1 (IEC958/AC3)", "Digital 5.1"},
	Profile{" Digital Stereo (HDMI)", "HDMI"},
	Profile{" Digital Surround 5.1 (HDMI)", "HDMI"},
	Profile{" Digital Surround 7.1 (HDMI)", "HDMI"},
	Profile{" Analog Surround 5.1", "5.1"},
	Profile{" Analog Surround 7.1", "7.1"},
	Profile{" Analog Stereo", ""},
	Profile{" Analog Mono", ""},
	Profile{" Stereo", ""},
	Profile{" Mono", ""},
	Profile{" Pro", ""},
};

constexpr array<string_view, 9> k_worn{"head", "earbud", "earphone", "airpods", "buds", "hyperx", "arctis", "wh-1000", "wf-1000"};
constexpr array<string_view, 5> k_loud{"speaker", "soundbar", "soundlink", "jbl", "boom"};

string to_lower(string_view text) {
	string out{text};
	ranges::transform(out, out.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
	return out;
}

bool has_any(string_view text, const auto& words) {
	return ranges::any_of(words, [text](string_view w) { return text.contains(w); });
}

}

namespace SysInfo {

AudioLabel describe_audio(string_view node, string_view description, DeviceRole role) {
	AudioLabel  out{};
	string_view name{description.empty() ? node : description};
	if(role == DeviceRole::Camera && name.ends_with(" (V4L2)"))
		name.remove_suffix(7);
	// More than one screen on a card: "Digital Stereo (HDMI 2)".
	constexpr string_view k_screen{" Digital Stereo (HDMI "};
	if(const auto at{name.rfind(k_screen)}; at != string_view::npos && at > 0 && name.ends_with(')')) {
		out.note_ = format("HDMI {}", name.substr(at + k_screen.size(), name.size() - at - k_screen.size() - 1));
		name      = name.substr(0, at);
	} else {
		for(const Profile& p : k_profiles)
			if(name.size() > p.tail_.size() && name.ends_with(p.tail_)) {
				name.remove_suffix(p.tail_.size());
				out.note_ = p.note_;
				break;
			}
	}
	out.name_ = name;

	const string lower{to_lower(description)};
	if(role != DeviceRole::Output) {
		out.kind_ = role == DeviceRole::Camera ? AudioKind::Camera : AudioKind::Microphone;
	} else if(out.note_.starts_with("HDMI")) {
		// The card's name says nothing about the screen on the other end.
		swap(out.name_, out.note_);
		out.kind_ = AudioKind::Display;
	} else if(has_any(lower, k_loud)) {
		out.kind_ = AudioKind::Speaker;
	} else if(has_any(lower, k_worn) || node.starts_with("bluez_output")) {
		out.kind_ = AudioKind::Headphones;
	}
	return out;
}

}
