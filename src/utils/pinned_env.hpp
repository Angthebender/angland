#pragma once

#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include <unistd.h>

// The island picks a graphics driver for itself through its environment. Programs it starts must choose for themselves.
namespace Utils {

inline constexpr const char* k_pinned_list{"ANGLAND_PINNED"}; // survives when the island replaces itself with another build

/// @brief Sets a variable that is meant for the island alone.
inline bool pin_env(const char* name, const std::string& value) {
	const char* const before{getenv(k_pinned_list)};
	return setenv(name, value.c_str(), 1) == 0 && setenv(k_pinned_list, ((before ? std::string{before} : "") + ":" + name + ":").c_str(), 1) == 0;
}

/// @brief Returns the environment without those.
[[nodiscard]] inline std::vector<std::string> get_clean_env() {
	const char* const        list{getenv(k_pinned_list)};
	const std::string        pinned{std::string{list ? list : ""} + ":" + k_pinned_list + ":"};
	std::vector<std::string> out{};
	for(char** entry{environ}; entry && *entry; ++entry) {
		const std::string_view text{*entry};
		if(!pinned.contains(":" + std::string{text.substr(0, text.find('='))} + ":"))
			out.emplace_back(text);
	}
	return out;
}

}
