#include "backend/effects/glass.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>

#include "backend/ipc.hpp"
#include "backend/wayland.hpp"
#include "utils/log.hpp"

using namespace std;

namespace {

constexpr string_view k_tag{"Glass"};
// Well under k_min_alpha and above the faint outer pixels of the edge.
constexpr float k_mask_threshold{.04f};

string get_stamp(const Glass::Look& look) {
	return look.is_on_ ? format("{}/{}", look.liquid_, look.frost_) : "off";
}

// The value our file left in Hyprland's Lua state; empty if it was not loaded.
string get_loaded() {
	// An error is the only way to get a value back.
	const string     reply{Ipc::Hyprland::request("eval error('<' .. tostring(angland_glass) .. '>')", k_tag)};
	const auto       begin{reply.rfind('<')};
	const auto       end{reply.rfind('>')};
	if(begin == string::npos || end == string::npos || end < begin)
		return {};
	const string value{reply.substr(begin + 1, end - begin - 1)};
	return value == "nil" ? string{} : value;
}

bool write(const string& text) {
	const filesystem::path path{Glass::get_path()};
	if(path.empty())
		return false;
	ifstream     file{path};
	const string old{istreambuf_iterator<char>{file}, istreambuf_iterator<char>{}};
	if(file.is_open() && old == text)
		return true;

	error_code             ec{};
	const filesystem::path temp{path.string() + ".new"};
	filesystem::create_directories(path.parent_path(), ec);
	{
		ofstream out{temp, ios::trunc};
		out << text;
		if(!out.flush()) {
			Log::logger(Log::LogLevel::Error, "{}: cannot write {}", k_tag, temp.string());
			return false;
		}
	}
	filesystem::rename(temp, path, ec);
	if(ec)
		Log::logger(Log::LogLevel::Error, "{}: cannot replace {}: {}", k_tag, path.string(), ec.message());
	return !ec;
}

}

namespace Glass {

filesystem::path get_path() {
	const char* const home{getenv("HOME")};
	return home ? filesystem::path{home} / ".config" / "angland" / "glass.lua" : filesystem::path{};
}

string build(const Look& look) {
	string text{format("-- Written by Angland. Change the look in Angland Settings.\nangland_glass = \"{}\"\n", get_stamp(look))};
	if(!look.is_on_)
		return text;

	const float liquid{static_cast<float>(min<uint8_t>(look.liquid_, 100)) / 100.f};
	const float frost{static_cast<float>(min<uint8_t>(look.frost_, 100)) / 100.f};
	// Every value is set, also those left at zero: a missing one would come from the user's own glass windows.
	const string values{format("brightness = {:.3f}, contrast = 1.0, saturation = 1.3, vibrancy = 0.2, vibrancy_darkness = 0.0, "
		"adaptive_dim = {:.3f}, adaptive_boost = 0.0, tint_color = 0x00000000, "
		"refraction_strength = {:.3f}, chromatic_aberration = {:.3f}, lens_distortion = 0.0, "
		"refraction_spread = 1.0, refraction_flow = 0.0, "
		"edge_thickness_px = {:.1f}, edge_height = {:.1f}, fresnel_reflection = {:.3f}, "
		"fresnel_strength = 0.0, specular_strength = 0.0, bevel_strength = {:.3f}, bevel_angle = -45.0",
		.86f - .26f * frost,
		.34f + .12f * frost,
		2.f * liquid,
		liquid,
		10.f + 16.f * liquid,
		8.f + 36.f * liquid,
		liquid > 0.f ? .3f + .6f * liquid : 0.f,
		liquid)};
	return text + format(R"_(if hl.plugin.hyprglass then
	local hg = hl.plugin.hyprglass
	hg.config({{ layers = {{ enabled = true }} }})
	hg.preset("angland", {{
		blur_strength = {:.3f}, blur_iterations = {}, glass_opacity = 1.0, noise_strength = 0.0,
		{},
		dark = {{ {} }},
		light = {{ {} }},
	}})
	hg.layer("{}", {{ preset = "angland", mask_mode = "contour", mask_threshold = {:.2f} }})
end
)_",
		.3f + 2.6f * frost,
		frost < .35f ? 1 : 2,
		values,
		values,
		values,
		Wayland::k_layer_namespace,
		k_mask_threshold);
}

State probe() {
	if(Ipc::Hyprland::get_socket_dir().empty() ||
		!Ipc::Hyprland::request("eval if not hl.plugin.hyprglass then error('none') end", k_tag).starts_with("ok"))
		return State::NoPlugin;
	return get_loaded().empty() ? State::NoLine : State::Ready;
}

void apply(const Look& look) {
	// The file is there before the user adds the line that loads it.
	if(!write(build(look)) || Ipc::Hyprland::get_socket_dir().empty())
		return;
	// hyprglass takes presets and layers only while the config is read.
	if(const string loaded{get_loaded()}; !loaded.empty() && loaded != get_stamp(look))
		static_cast<void>(Ipc::Hyprland::request("reload config-only", k_tag));
}

}
