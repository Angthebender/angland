#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What apps want to tell the user. It lives only as long as it is waiting or shown: never in a log, never on disk.
namespace Notifications {

using Clock = std::chrono::steady_clock;

enum class Urgency : uint8_t {
	Low,
	Normal,
	Critical, // stays until it is answered
};

/// @brief Why a notification went away, in the numbers of the specification.
enum class Reason : uint32_t {
	Expired   = 1,
	Dismissed = 2,
	Withdrawn = 3, // the app took it back
};

struct Action {
	std::string key_{};
	std::string label_{};
};

/// @brief A picture as it came over the bus: 8 bits per channel, RGB or RGBA.
struct Picture {
	int                  width_{};
	int                  height_{};
	int                  stride_{};
	int                  channels_{};
	std::vector<uint8_t> data_{};
};

struct Message {
	uint32_t                  id_{};
	std::string               app_{};    // its name for people
	std::string               app_id_{}; // its desktop entry, if it says so
	std::string               title_{};
	std::string               body_{}; // one paragraph of plain text
	std::string               image_{}; // a path, or an icon's name: the picture of what this is about
	std::string               icon_{};  // the same for the app
	std::string               tag_{};   // a newer one with the same tag takes its place
	std::optional<Picture>    picture_{};
	std::vector<Action>       actions_{}; // without the default one
	bool                      has_default_{}; // a click on it means something to the app
	Urgency                   urgency_{Urgency::Normal};
	std::chrono::milliseconds timeout_{-1}; // -1: ours to decide
};

inline constexpr uint32_t         k_own_id{0}; // a message of the island itself; apps count from 1
inline constexpr std::string_view k_default_action{"default"};
inline constexpr size_t           k_max_title{160};
inline constexpr size_t           k_max_body{600};
inline constexpr size_t           k_max_name{100};
inline constexpr size_t           k_max_path{4096};
inline constexpr size_t           k_max_actions{3};
inline constexpr int              k_max_picture{1024};

/// @brief Makes one paragraph of plain text: no markup, no line breaks, not longer than `max_size` bytes.
[[nodiscard]] std::string to_plain_text(std::string_view text, size_t max_size);

/// @brief Returns the file of a "file://" address, or the text as it is.
[[nodiscard]] std::string to_path(std::string_view address);

/// @brief Returns true if the numbers of a picture fit together.
[[nodiscard]] bool is_sound(const Picture& picture, int bits);

/// @brief Returns true if a window of this class belongs to the app that sent a message.
[[nodiscard]] bool is_same_app(std::string_view window_class, std::string_view app_id, std::string_view app_name);

/// @brief Messages that wait for their turn.
class Queue {
public:
	/// @brief Adds a message, in the place of an older one it replaces. Returns the id of one that had to go for it.
	std::optional<uint32_t> push(Message message, Clock::time_point now);

	/// @brief Takes the next one: critical ones first.
	[[nodiscard]] std::optional<Message> pop();

	/// @brief Takes one out; false if it is not here.
	bool remove(uint32_t id);

	/// @brief Takes out what is no news any more and returns it.
	std::vector<uint32_t> drop_old(Clock::time_point now);

	[[nodiscard]] bool is_empty() const { return waiting_.empty(); }

	/// @brief Takes out all.
	std::vector<uint32_t> clear();

private:
	static constexpr size_t               k_max{20};
	static constexpr std::chrono::minutes k_news{3};

	struct Waiting {
		Message           message_{};
		Clock::time_point since_{};
	};

	std::deque<Waiting> waiting_{};

	std::vector<uint32_t> take_if(const std::function<bool(const Waiting&)>& is_wanted);
};

/// @brief Returns true if `next` takes the place of `old`.
[[nodiscard]] bool is_replacement(const Message& old, const Message& next);

}
