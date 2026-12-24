#include "backend/calendar/feed.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <vector>

#include <poll.h>

#include "lyricsmpris/detail/http.hpp"

using namespace std;
using namespace std::chrono;

namespace {

constexpr auto k_timeout{30'000ms};
constexpr auto k_wait{200ms}; // how long a stopped download() may go on

constexpr array<string_view, 9>
	k_names{"ok", "unchanged", "offline", "not_found", "denied", "not_calendar", "too_large", "not_secure", "failed"};

}

namespace Feed {

unique_ptr<LyricsMpris::Detail::Http> make_client() {
	LyricsMpris::Options options{};
	options.max_response_bytes_ = k_max_bytes;
	options.max_connections_    = 2;
	options.request_timeout_    = k_timeout;
	auto client{LyricsMpris::Detail::Http::create(options)};
	return client ? std::move(*client) : nullptr;
}

LyricsMpris::Detail::HttpRequest make_request(uint64_t id, const string& link) {
	// Only the test hook of debug builds lets another scheme get this far.
	return {.id_ = id, .url_ = link, .is_https_only_ = link.starts_with("https:")};
}

Result judge(const LyricsMpris::Detail::HttpResponse& response) {
	if(response.is_too_large_)
		return Result::TooLarge;
	switch(response.error_) {
		case CURLE_OK:
			break;
		case CURLE_COULDNT_RESOLVE_PROXY:
		case CURLE_COULDNT_RESOLVE_HOST:
		case CURLE_COULDNT_CONNECT:
		case CURLE_OPERATION_TIMEDOUT:
		case CURLE_SEND_ERROR:
		case CURLE_RECV_ERROR:
		case CURLE_GOT_NOTHING:
		case CURLE_PARTIAL_FILE:
			return Result::Offline;
		case CURLE_PEER_FAILED_VERIFICATION:
		case CURLE_SSL_CONNECT_ERROR:
		case CURLE_SSL_ISSUER_ERROR:
		case CURLE_UNSUPPORTED_PROTOCOL: // a redirect away from https
			return Result::NotSecure;
		default:
			return Result::Failed;
	}
	switch(response.status_) {
		case 200:
			return Result::Ok;
		case 304:
			return Result::Unchanged;
		case 401:
		case 403:
			return Result::Denied;
		case 404:
		case 410:
			return Result::NotFound;
		default:
			return Result::Failed;
	}
}

expected<string, Result> download(const string& link, stop_token stop) {
	const auto client{make_client()};
	if(!client || !client->enqueue(make_request(1, link)))
		return unexpected(Result::Failed);
	vector<pollfd> fds{};
	while(!stop.stop_requested()) {
		const auto interest{client->get_poll_fds()};
		fds.assign(interest.begin(), interest.end());
		auto wait{duration_cast<milliseconds>(k_wait)};
		if(const auto deadline{client->get_deadline()})
			wait = clamp(ceil<milliseconds>(*deadline - steady_clock::now()), 0ms, wait);
		if(poll(fds.data(), fds.size(), static_cast<int>(wait.count())) == -1 && errno != EINTR)
			return unexpected(Result::Failed);
		auto responses{client->process(fds, steady_clock::now())};
		if(!responses)
			return unexpected(Result::Failed);
		if(responses->empty())
			continue;
		if(const Result result{judge(responses->front())}; result != Result::Ok)
			return unexpected(result);
		return std::move(responses->front().body_);
	}
	return unexpected(Result::Failed);
}

expected<Ics::Calendar, Result> load(const string& link, stop_token stop) {
	const auto body{download(link, stop)};
	if(!body)
		return unexpected(body.error());
	auto calendar{Ics::parse(*body, stop)};
	if(!calendar)
		return unexpected(Result::NotCalendar);
	return std::move(*calendar);
}

string_view to_string(Result result) {
	return k_names[static_cast<size_t>(result)];
}

Result from_string(string_view name) {
	const auto it{ranges::find(k_names, name)};
	return it == k_names.end() ? Result::Failed : static_cast<Result>(it - k_names.begin());
}

}
