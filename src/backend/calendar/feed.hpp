#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <stop_token>
#include <string>
#include <string_view>

#include "backend/calendar/ics.hpp"

namespace LyricsMpris::Detail {
class Http;
struct HttpRequest;
struct HttpResponse;
}

// Loading a calendar from its link. Nothing in here puts the link or what came back into a message.
namespace Feed {

/// @brief How loading a calendar went.
enum class Result : uint8_t {
	Ok,
	Unchanged,   // the events we have are still right
	Offline,     // no connection, or no answer in time
	NotFound,    // the link is dead: reset, or no longer shared
	Denied,      // the server wants a login
	NotCalendar, // something else came back, mostly a web page
	TooLarge,
	NotSecure, // the certificate is wrong, or it led to a page without encryption
	Failed,    // the server had a problem
};

inline constexpr size_t k_max_bytes{size_t{10} * 1024 * 1024};

/// @brief Makes the client for calendars; nullptr if libcurl cannot be used.
[[nodiscard]] std::unique_ptr<LyricsMpris::Detail::Http> make_client();

/// @brief Describes the download of a link that normalize_link() returned.
[[nodiscard]] LyricsMpris::Detail::HttpRequest make_request(uint64_t id, const std::string& link);

/// @brief Says how a download went; Ok means that the body may be parsed.
[[nodiscard]] Result judge(const LyricsMpris::Detail::HttpResponse& response);

/// @brief Downloads one document and returns when that is done. Not for the frame loop.
[[nodiscard]] std::expected<std::string, Result> download(const std::string& link, std::stop_token stop);

/// @brief Loads and reads one calendar and returns when that is done. Not for the frame loop.
[[nodiscard]] std::expected<Ics::Calendar, Result> load(const std::string& link, std::stop_token stop);

/// @brief Returns a short name for a result, for the state file.
[[nodiscard]] std::string_view to_string(Result result);

/// @brief Reads a name written by to_string(); Failed if it is none.
[[nodiscard]] Result from_string(std::string_view name);

}
