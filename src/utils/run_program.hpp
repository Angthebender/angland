#pragma once

#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace Utils {

/// @brief Runs a program to its end and returns what it wrote; nullopt if it failed or took longer than five seconds. For workers only.
[[nodiscard]] std::optional<std::string> run_program(std::vector<std::string> words, const std::stop_token& token);

}
