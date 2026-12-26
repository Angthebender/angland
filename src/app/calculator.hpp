#pragma once

#include <optional>
#include <string>
#include <string_view>

// The sums people type into a search field.
namespace Calculator {

/// @brief Works out `text`: + - * / ^ %, brackets, sqrt and pi. Of "1+2 = 3 * 4" only what follows the last "=" counts. Nothing for a
/// number alone, for what is not finished, and for what has no answer.
[[nodiscard]] std::optional<double> evaluate(std::string_view text);

/// @brief The same as people write it: "0.3", "1048576".
[[nodiscard]] std::string get_answer(std::string_view text);

/// @brief Returns whether `text` begins like a sum, finished or not.
[[nodiscard]] bool is_sum(std::string_view text);

}
