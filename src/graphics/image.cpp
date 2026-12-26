#include "graphics/image.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>

#include "stb_image.h"
#include "utils/log.hpp"

using namespace std;

namespace Image {
namespace {

using Decoded = unique_ptr<unsigned char, decltype(&stbi_image_free)>;

constexpr int k_rgba{4};

optional<Pixels> shrink_decoded(const Decoded& src, int w, int h, int side) {
	if(!src) {
		Log::logger(Log::LogLevel::Warning, "Failed to decode image: {}", stbi_failure_reason());
		return nullopt;
	}
	const auto size{static_cast<size_t>(w) * static_cast<size_t>(h) * k_rgba};
	return shrink_square({src.get(), size}, w, h, w * k_rgba, k_rgba, side);
}

}

optional<Pixels> shrink_square(span<const uint8_t> data, int w, int h, int stride, int channels, int side) {
	const int crop{min(w, h)};
	const int out{min(side, crop)};
	if(out <= 0 || (channels != 3 && channels != 4))
		return nullopt;
	const int x0{(w - crop) / 2};
	const int y0{(h - crop) / 2};

	Pixels pixels{out, out, Texture::Format::RGBA8, PageVector<uint8_t>(static_cast<size_t>(out) * out * 4)};
	for(int oy{0}; oy < out; ++oy) {
		const int sy0{y0 + oy * crop / out};
		const int sy1{max(sy0 + 1, y0 + (oy + 1) * crop / out)};
		for(int ox{0}; ox < out; ++ox) {
			const int sx0{x0 + ox * crop / out};
			const int sx1{max(sx0 + 1, x0 + (ox + 1) * crop / out)};

			uint32_t sum[4]{};
			for(int sy{sy0}; sy < sy1; ++sy) {
				const uint8_t* row{data.data() + static_cast<size_t>(sy) * stride + static_cast<size_t>(sx0) * channels};
				for(int sx{sx0}; sx < sx1; ++sx, row += channels)
					for(int c{0}; c < 4; ++c)
						sum[c] += c < channels ? row[c] : 255;
			}
			const uint32_t n{static_cast<uint32_t>((sy1 - sy0) * (sx1 - sx0))};
			uint8_t*       dst{pixels.data_.data() + (static_cast<size_t>(oy) * out + ox) * 4};
			for(int c{0}; c < 4; ++c)
				dst[c] = static_cast<uint8_t>((sum[c] + n / 2) / n);
		}
	}
	return pixels;
}

constexpr int64_t k_max_square_pixels{int64_t{4096} * 4096};

optional<Pixels> decode_square(span<const uint8_t> encoded, int side) {
	if(encoded.empty() || side <= 0 || encoded.size() > static_cast<size_t>(numeric_limits<int>::max()))
		return nullopt;
	// A file of a few kB can claim gigabytes of pixels, and covers come from the internet.
	int        w{}, h{}, channels{};
	const auto size{static_cast<int>(encoded.size())};
	if(!stbi_info_from_memory(encoded.data(), size, &w, &h, &channels) || int64_t{w} * h > k_max_square_pixels)
		return nullopt;
	const Decoded src{
		stbi_load_from_memory(encoded.data(), size, &w, &h, &channels, k_rgba), &stbi_image_free};
	return shrink_decoded(src, w, h, side);
}

optional<Pixels> load_square(const char* path, int side) {
	int w{}, h{}, channels{};
	if(side <= 0 || !stbi_info(path, &w, &h, &channels) || int64_t{w} * h > k_max_square_pixels)
		return nullopt;
	const Decoded src{stbi_load(path, &w, &h, &channels, k_rgba), &stbi_image_free};
	return shrink_decoded(src, w, h, side);
}

optional<Pixels> load_icon(const char* path, int side) {
	int w{}, h{}, channels{};
	if(side <= 0 || !stbi_info(path, &w, &h, &channels) || int64_t{w} * h > k_max_square_pixels)
		return nullopt;
	const Decoded src{stbi_load(path, &w, &h, &channels, k_rgba), &stbi_image_free};
	if(!src)
		return nullopt;
	const int    from{max(w, h)};
	const int    out{min(side, from)};
	const double scale{static_cast<double>(from) / out};
	const int    left{(from - w) / 2};
	const int    top{(from - h) / 2};
	Pixels       pixels{out, out, Texture::Format::RGBA8, PageVector<uint8_t>(static_cast<size_t>(out) * out * 4)};
	uint8_t*     dst{pixels.data_.data()};
	for(int y{}; y < out; ++y) {
		const int y0{static_cast<int>(y * scale)};
		const int y1{max(static_cast<int>((y + 1) * scale), y0 + 1)};
		for(int x{}; x < out; ++x, dst += 4) {
			const int x0{static_cast<int>(x * scale)};
			const int x1{max(static_cast<int>((x + 1) * scale), x0 + 1)};
			// A pixel counts as much as it can be seen, or the color behind clear ones would show at the edges.
			array<uint64_t, 3> sum{};
			uint64_t           alpha{};
			for(int sy{max(y0 - top, 0)}; sy < min(y1 - top, h); ++sy)
				for(int sx{max(x0 - left, 0)}; sx < min(x1 - left, w); ++sx) {
					const uint8_t* const p{src.get() + (static_cast<size_t>(sy) * w + sx) * k_rgba};
					for(size_t c{}; c < 3; ++c)
						sum[c] += static_cast<uint64_t>(p[c]) * p[3];
					alpha += p[3];
				}
			const auto n{static_cast<uint64_t>(y1 - y0) * static_cast<uint64_t>(x1 - x0)};
			for(size_t c{}; c < 3; ++c)
				dst[c] = alpha == 0 ? 0 : static_cast<uint8_t>((sum[c] + alpha / 2) / alpha);
			dst[3] = static_cast<uint8_t>((alpha + n / 2) / n);
		}
	}
	return pixels;
}

optional<Pixels> load_cover(const char* path, int width, int height) {
	constexpr int64_t k_max_pixels{int64_t{80} * 1000 * 1000}; // 240 MB while it is decoded
	int               w{}, h{}, channels{};
	if(width <= 0 || height <= 0 || !stbi_info(path, &w, &h, &channels) || int64_t{w} * h > k_max_pixels)
		return nullopt;
	const unique_ptr<unsigned char, decltype(&stbi_image_free)> src{stbi_load(path, &w, &h, &channels, 3), &stbi_image_free};
	if(!src)
		return nullopt;

	const double scale{min(static_cast<double>(w) / width, static_cast<double>(h) / height)};
	const double left{(w - width * scale) / 2.};
	const double top{(h - height * scale) / 2.};
	const auto   edge = [scale](double from, int i, int end) { return clamp(static_cast<int>(from + i * scale), 0, end); };
	Pixels       pixels{width, height, Texture::Format::RGBA8, PageVector<uint8_t>(static_cast<size_t>(width) * height * 4)};
	uint8_t*     dst{pixels.data_.data()};
	for(int y{}; y < height; ++y) {
		const int y0{min(edge(top, y, h), h - 1)};
		const int y1{max(edge(top, y + 1, h), y0 + 1)};
		for(int x{}; x < width; ++x, dst += 4) {
			const int       x0{min(edge(left, x, w), w - 1)};
			const int       x1{max(edge(left, x + 1, w), x0 + 1)};
			array<uint32_t, 3> sum{};
			for(int sy{y0}; sy < y1; ++sy) {
				const uint8_t* from{src.get() + (static_cast<size_t>(sy) * w + x0) * 3};
				for(int sx{x0}; sx < x1; ++sx, from += 3)
					for(size_t c{}; c < 3; ++c)
						sum[c] += from[c];
			}
			const auto n{static_cast<uint32_t>((y1 - y0) * (x1 - x0))};
			for(size_t c{}; c < 3; ++c)
				dst[c] = static_cast<uint8_t>((sum[c] + n / 2) / n);
			dst[3] = 255;
		}
	}
	return pixels;
}

optional<Pixels> load_strip(const char* path, int frames, int side) {
	// Native channels: the last one is alpha, or the grey itself in a one-channel file.
	int                                                         w{}, h{}, channels{};
	const unique_ptr<unsigned char, decltype(&stbi_image_free)> src{stbi_load(path, &w, &h, &channels, 0),
		&stbi_image_free};
	if(!src) {
		Log::logger(Log::LogLevel::Warning, R"_(Failed to load image path="{}": {})_", path, stbi_failure_reason());
		return nullopt;
	}
	if(frames <= 0 || side <= 0 || w != h * frames || channels == 3) {
		Log::logger(Log::LogLevel::Warning, R"_(Not a strip of {} square masks, path="{}")_", frames, path);
		return nullopt;
	}

	const int cell{h};
	const int out{min(side, cell)};
	const int ow{out * frames};

	struct Tap {
		int   i_{};
		float w_{};
	};

	vector<vector<Tap>> taps(static_cast<size_t>(out));
	const float         ratio{static_cast<float>(cell) / static_cast<float>(out)};
	for(int o{0}; o < out; ++o) {
		const float a{static_cast<float>(o) * ratio}, b{a + ratio};
		for(int i{static_cast<int>(a)}; static_cast<float>(i) < b && i < cell; ++i) {
			const float cover{min(b, static_cast<float>(i + 1)) - max(a, static_cast<float>(i))};
			if(cover > 0.f)
				taps[static_cast<size_t>(o)].push_back({i, cover / ratio});
		}
	}

	const size_t        alpha{static_cast<size_t>(channels - 1)};
	PageVector<float>   mid(static_cast<size_t>(out) * h);
	Pixels              pixels{ow, out, Texture::Format::R8, PageVector<uint8_t>(static_cast<size_t>(ow) * out)};
	for(int f{0}; f < frames; ++f) {
		ranges::fill(mid, 0.f);
		for(int y{0}; y < cell; ++y) {
			const uint8_t* row{src.get() + (static_cast<size_t>(y) * w + static_cast<size_t>(f) * cell) * channels};
			for(int o{0}; o < out; ++o) {
				float& d{mid[static_cast<size_t>(y) * out + o]};
				for(const Tap& t : taps[static_cast<size_t>(o)])
					d += row[static_cast<size_t>(t.i_) * channels + alpha] * t.w_;
			}
		}

		for(int o{0}; o < out; ++o)
			for(int x{0}; x < out; ++x) {
				float acc{};
				for(const Tap& t : taps[static_cast<size_t>(o)])
					acc += mid[static_cast<size_t>(t.i_) * out + x] * t.w_;
				pixels.data_[static_cast<size_t>(o) * ow + static_cast<size_t>(f) * out + x] =
					static_cast<uint8_t>(lround(clamp(acc, 0.f, 255.f)));
			}
	}
	return pixels;
}

}
