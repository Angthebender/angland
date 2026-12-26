#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "graphics/texture.hpp"
#include "utils/page_allocator.hpp"

namespace Image {

/// @brief Decoded 8-bit pixels, top-down, tightly packed: RGBA, or one coverage byte for a mask.
struct Pixels {
	int                 width_{};
	int                 height_{};
	Texture::Format     format_{};
	PageVector<uint8_t> data_{};
};

/// @brief Decodes an encoded image and center-crops it to a `side` x `side` square, area-averaged down.
[[nodiscard]] std::optional<Pixels> decode_square(std::span<const uint8_t> encoded, int side);

/// @brief The same for a file; one that is unreasonably large is refused.
[[nodiscard]] std::optional<Pixels> load_square(const char* path, int side);

/// @brief Loads a picture with see-through parts whole into a `side` x `side` square, area-averaged down.
[[nodiscard]] std::optional<Pixels> load_icon(const char* path, int side);

/// @brief The same as decode_square() for pixels that are there already, with 3 or 4 bytes each and `stride` bytes per row.
[[nodiscard]] std::optional<Pixels>
shrink_square(std::span<const uint8_t> data, int width, int height, int stride, int channels, int side);

/// @brief Loads a picture from `path` and crops it around its middle to `width` x `height`, area-averaged down.
[[nodiscard]] std::optional<Pixels> load_cover(const char* path, int width, int height);

/// @brief Loads a horizontal strip of `frames` square masks from `path`, area-averaged down to `side` px. The mask
/// is the alpha channel, or the grey itself in a file without one.
[[nodiscard]] std::optional<Pixels> load_strip(const char* path, int frames, int side);

}
