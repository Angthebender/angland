#include "backend/effects/glass.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string_view>
#include <system_error>

#include "backend/ipc.hpp"
#include "backend/wayland.hpp"
#include "utils/log.hpp"

using namespace std;

namespace {

constexpr string_view k_tag{"Glass"};
// Well under k_min_alpha. From here to the tint's own alpha the glass fades in, so an edge pixel that is half covered
// gets half the glass. Without that the outline is a staircase.
constexpr float k_mask_threshold{.02f};
// Count up when build() changes, or an updated island keeps the old look until Hyprland reloads.
constexpr int k_recipe{3};

string get_stamp(const Glass::Look& look) {
	return look.is_on_ ? format("{}/{}/{:.2f}/{:.2f}/{}", look.liquid_, look.frost_, look.scale_, look.alpha_, k_recipe) : "off";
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
	// The bend fades out exponentially from the rim and reaches zero about where the pill's two edges would meet, so
	// the glass reads as one curved surface. hyprglass's physical lens
	// (edge_height) ends at a fixed width and leaves a visible seam there.
	// Every value is set, also those left at zero: a missing one would come from the user's own glass windows.
	const string values{format("brightness = {:.3f}, contrast = 1.0, saturation = 1.3, vibrancy = 0.2, vibrancy_darkness = 0.0, "
		"adaptive_dim = {:.3f}, adaptive_boost = 0.0, tint_color = 0x00000000, "
		"refraction_strength = {:.3f}, chromatic_aberration = {:.3f}, lens_distortion = 0.0, "
		"refraction_spread = 0.0, refraction_flow = 0.0, "
		"edge_thickness_px = {:.1f}, edge_height = 0.0, fresnel_reflection = 0.0, "
		"fresnel_strength = {:.3f}, specular_strength = 0.0, bevel_strength = {:.3f}, bevel_angle = -45.0",
		.86f - .26f * frost,
		.34f + .12f * frost,
		.53f * liquid * look.scale_,
		.67f * liquid,
		4.f + 6.f * liquid,
		.14f * liquid,
		.16f * liquid)}; // more, and a gray band lies inside the rim over a bright wallpaper
	return text + format(R"_(if hl.plugin.hyprglass then
	local hg = hl.plugin.hyprglass
	hg.config({{ layers = {{ enabled = true }} }})
	hg.preset("angland", {{
		blur_strength = {:.3f}, blur_iterations = {}, glass_opacity = 1.0, noise_strength = 0.0,
		{},
		dark = {{ {} }},
		light = {{ {} }},
	}})
	hg.layer("{}", {{ preset = "angland", mask_mode = "contour", mask_threshold = {:.2f}, mask_feather = {:.3f} }})
end
)_",
		(.15f + 1.3f * frost) * look.scale_,
		frost < .35f ? 1 : 2,
		values,
		values,
		values,
		Wayland::k_layer_namespace,
		k_mask_threshold,
		clamp(look.alpha_, k_min_alpha, 1.f) - k_mask_threshold);
}

State probe() {
	if(Ipc::Hyprland::get_socket_dir().empty() ||
		!Ipc::Hyprland::request("eval if not hl.plugin.hyprglass then error('none') end", k_tag).starts_with("ok"))
		return State::NoPlugin;
	return get_loaded().empty() ? State::NoLine : State::Ready;
}

float parse_scale(string_view monitors) {
	constexpr string_view k_key{"\"scale\":"};
	optional<float>       least{};
	for(size_t at{}; (at = monitors.find(k_key, at)) != string_view::npos;) {
		at = min(monitors.find_first_not_of(' ', at + k_key.size()), monitors.size());
		float      value{};
		const auto result{from_chars(monitors.data() + at, monitors.data() + monitors.size(), value)};
		if(result.ec == errc{} && value > 0.f)
			least = min(least.value_or(value), value);
	}
	return clamp(least.value_or(1.f), .5f, 4.f);
}

void apply(Look look) {
	if(look.is_on_ && !Ipc::Hyprland::get_socket_dir().empty())
		look.scale_ = parse_scale(Ipc::Hyprland::request("j/monitors", k_tag));
	error_code ec{};
	const bool is_first{!filesystem::exists(get_path(), ec)};
	if(!write(build(look)) || Ipc::Hyprland::get_socket_dir().empty())
		return;
	// hyprglass takes presets and layers only while the config is read. A line added before the file existed has loaded
	// nothing yet, which looks like no line; one reload finds out.
	const string loaded{get_loaded()};
	if(loaded.empty() ? is_first : loaded != get_stamp(look))
		static_cast<void>(Ipc::Hyprland::request("reload config-only", k_tag));
}

}
