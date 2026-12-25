#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "backend/notifications/message.hpp"
#include "graphics/image.hpp"

// What apps have said, to read it again later. It lives in memory only: nothing of it is ever written to disk or logged.
namespace Inbox {

struct Entry {
	uint32_t                             id_{}; // of the message
	std::string                          app_{}, app_id_{}, tag_{};
	std::string                          title_{}, body_{};
	std::chrono::system_clock::time_point time_{};
	std::shared_ptr<const Image::Pixels> picture_{};
};

/// @brief Sets who hears of every change.
void set_listener(void (*listener)());

/// @brief Keeps a message; it takes the place of the one it replaces, and the oldest leave when there are too many.
void add(const Notifications::Message& message);

/// @brief Adds the picture once it is loaded.
void set_picture(uint32_t id, std::shared_ptr<const Image::Pixels> picture);

/// @brief Returns the picture of a message, or nullptr.
[[nodiscard]] std::shared_ptr<const Image::Pixels> find_picture(uint32_t id);

/// @brief Forgets a message.
void remove(uint32_t id);

/// @brief Forgets all of them.
void clear();

/// @brief Returns the messages, newest first.
[[nodiscard]] std::span<const Entry> get_entries();

}
