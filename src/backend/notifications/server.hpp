#pragma once

#include <cstdint>
#include <string_view>

#include <poll.h>

#include "backend/notifications/message.hpp"

// org.freedesktop.Notifications on the session bus. The name is taken only while nobody else has it; behind another
// notification service Angland waits in line and never pushes it out.
namespace Notifications {

struct Callbacks {
	void (*on_message_)(Message message){};
	void (*on_withdrawn_)(uint32_t id){}; // the app took it back
};

/// @brief Connects and asks for the name; does nothing if it is running.
void start(const Callbacks& callbacks);

void stop();

/// @brief Tells the app that its notification is gone.
void close(uint32_t id, Reason reason);

/// @brief Tells the app what the user chose.
void invoke(uint32_t id, std::string_view action);

[[nodiscard]] pollfd get_poll_fd();

void process();

}
