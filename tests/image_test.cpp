#include <cstdint>
#include <cstdio>
#include <vector>

#include "graphics/image.hpp"

namespace {

/// @brief A grey BMP of 1 bit per pixel: small on disk, 32 times as large once it is decoded.
std::vector<uint8_t> make_bmp(uint32_t side) {
	const uint32_t       stride{(side + 31) / 32 * 4};
	std::vector<uint8_t> out(size_t{62} + size_t{stride} * side);
	const auto           put = [&out](size_t at, uint32_t value) {
		for(size_t i{}; i < 4; ++i)
			out[at + i] = static_cast<uint8_t>(value >> (8 * i));
	};
	out[0] = 'B';
	out[1] = 'M';
	put(2, static_cast<uint32_t>(out.size()));
	put(10, 62); // where the pixels begin
	put(14, 40);
	put(18, side);
	put(22, side);
	put(26, 1U | (1U << 16)); // one plane, one bit
	put(54, 0x00808080);
	put(58, 0x00ffffff);
	return out;
}

}

int main() {
	int        failures{};
	const auto check = [&failures](bool is_ok, const char* what) {
		if(!is_ok) {
			++failures;
			std::printf("FAIL %s\n", what);
		}
	};
	const auto small{Image::decode_square(make_bmp(256), 64)};
	check(small && small->width_ == 64 && small->height_ == 64, "a cover of 256 pixels is shown");
	check(!Image::decode_square(make_bmp(8192), 64), "a cover of 8192 pixels is refused");
	check(!Image::decode_square({}, 64), "nothing gives nothing");
	std::printf(failures == 0 ? "image: ok\n" : "image: %d failed\n", failures);
	return failures;
}
