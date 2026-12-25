#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include <poll.h>

#include "graphics/image.hpp"

// The pictures of the user's wallpaper folder, and the program that puts one of them on the screens. All of it happens
// away from the frame loop, and nothing is kept once the page is closed.
namespace Wallpapers {

struct Entry {
	std::string   path_{};
	Image::Pixels thumb_{};     // empty until it is decoded
	bool          is_asked_{};  // it is being decoded, or cannot be
};

/// @brief What one looks for in the folder.
enum class Status : unsigned char {
	Loading,
	Ready,
	Empty,  // no pictures, or no folder
	NoTool, // nothing here can show a wallpaper
};

/// @brief Reads the folder; thumbnails are made `width` x `height` pixels large. `listener` runs when something changed.
void open(int width, int height, void (*listener)());

/// @brief Forgets the pictures and ends what is still running.
void close();

[[nodiscard]] Status get_status();

/// @brief Returns the folder as people write it: "~/Wallpaper".
[[nodiscard]] std::string get_folder_name();

[[nodiscard]] std::span<Entry> get_entries();

/// @brief Returns the index of the picture on the screens; get_entries().size() if it is none of them.
[[nodiscard]] std::size_t get_current();

/// @brief Decodes the thumbnail of a picture that has come into view.
void want_thumb(std::size_t index);

/// @brief Puts a picture on every screen.
void choose(std::size_t index);

/// @brief Waits for what is running and ends the thread.
void shutdown();

/// @brief Returns the fd the main loop has to watch, or -1.
[[nodiscard]] int get_fd();

/// @brief Takes over finished work.
void process();

}
