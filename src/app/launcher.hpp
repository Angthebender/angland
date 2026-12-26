#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "backend/apps/apps.hpp"
#include "graphics/image.hpp"

// The programs for the Apps page. They are read and their icons made away from the frame loop, and nothing is kept once it is closed.
namespace Launcher {

/// @brief The picture of a program.
struct Icon {
	Image::Pixels pixels_{};   // empty until it is there
	bool          is_asked_{}; // it is on its way
	bool          is_missing_{};
};

/// @brief Reads what is installed; icons are made `side` pixels large. `listener` runs when something changed.
void open(int side, void (*listener)());

/// @brief Forgets all of it.
void close();

/// @brief Returns whether the programs are there.
[[nodiscard]] bool is_ready();

[[nodiscard]] std::span<const Apps::App> get_apps();

[[nodiscard]] const Icon& get_icon(std::size_t index);

/// @brief Asks for the picture of a program that has come into view.
void want_icon(std::size_t index);

/// @brief Returns the programs that fit `query`, best first.
[[nodiscard]] std::vector<std::size_t> find(std::string_view query);

/// @brief Starts a program and remembers that it was used; false if that did not work.
bool start(std::size_t index);

/// @brief Puts text on the clipboard; false without wl-copy.
bool copy(const std::string& text);

/// @brief Waits for what is running and ends the thread.
void shutdown();

/// @brief Returns the fd the main loop has to watch, or -1.
[[nodiscard]] int get_fd();

/// @brief Takes over finished work.
void process();

}
