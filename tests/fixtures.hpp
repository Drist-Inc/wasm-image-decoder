#pragma once

#include <wasm_image_decoder/decoder.hpp>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "%s:%d failed %s\n", __FILE__, __LINE__, #condition); \
    std::abort(); \
} } while (false)

namespace fixtures {
using namespace wasm_image_decoder;
using Bytes = std::vector<std::uint8_t>;

inline Bytes load(const char* name) {
    std::ifstream file(std::string(WASM_IMG_DATA) + name, std::ios::binary);
    CHECK(file);
    Bytes data(std::istreambuf_iterator<char>{file}, {});
    CHECK(!file.bad() && !data.empty());
    return data;
}

inline Bytes square_bmp(std::uint32_t side) {
    auto data = load("bottom32.bmp");
    const auto pixel_bytes = side * side * 4;
    data.resize(54 + pixel_bytes, 0xa5);
    auto put = [&](size_t offset, std::uint32_t value) {
        for (unsigned i = 0; i < 4; ++i)
            data[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
    };
    put(2, 54 + pixel_bytes);
    put(18, side);
    put(22, side);
    put(34, pixel_bytes);
    return data;
}

struct Sample {
    const char* name;
    ImageFormat format;
    std::uint32_t width = 3;
    std::uint32_t height = 2;
};

inline constexpr Sample samples[] = {
    {"rgba.png",ImageFormat::Png}, {"baseline.jpg",ImageFormat::Jpeg,24,16},
    {"animated.gif",ImageFormat::Gif}, {"bottom24.bmp",ImageFormat::Bmp},
    {"rgb.png",ImageFormat::Png}, {"gray.png",ImageFormat::Png},
    {"indexed.png",ImageFormat::Png}, {"adam7.png",ImageFormat::Png,9,9},
    {"progressive.jpg",ImageFormat::Jpeg,24,16}, {"static.gif",ImageFormat::Gif},
    {"top24.bmp",ImageFormat::Bmp}, {"bottom32.bmp",ImageFormat::Bmp}, {"top32.bmp",ImageFormat::Bmp}
};

inline Bytes oriented(const Bytes& jpeg, std::uint8_t value) {
    Bytes out = {0xff,0xd8,0xff,0xe1,0,34,'E','x','i','f',0,0,
                 'I','I',42,0,8,0,0,0,1,0,0x12,1,3,0,1,0,0,0,value,0,0,0,0,0,0,0};
    out.insert(out.end(),jpeg.begin()+2,jpeg.end());
    return out;
}
} // namespace fixtures
