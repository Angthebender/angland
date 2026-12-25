#pragma once

#include <poll.h>

// Networks of colleges, hotels and trains often join at once, but let nothing through until a web page was filled in.
// NetworkManager finds that out and says so; this waits for its word, also while the Wi-Fi page is closed.
namespace Wifi::Portal {

/// @brief Starts to listen. on_change(true) comes when a page has to be filled in, on_change(false) when that is over.
void start(void (*on_change)(bool needs_sign_in));

void stop();

[[nodiscard]] pollfd get_poll_fd();

void process();

}
