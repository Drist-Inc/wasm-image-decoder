#include "fixtures.hpp"
#include <algorithm>
#include <string_view>

using namespace fixtures;
using Pixel = std::array<uint8_t, 4>;
constexpr Pixel colors[] = {{240,16,24,255},{24,224,40,255},{32,48,232,255},
                            {224,208,32,255},{48,192,208,255},{192,48,176,255}};
constexpr uint8_t alpha[] = {0,31,64,127,192,255};

void verify(const Image& image, const Sample& sample, PixelOrder order, std::string_view tiles = "012345") {
    CHECK(image.width == sample.width && image.height == sample.height && image.format == sample.format);
    CHECK(image.pixels.size() == image.width * image.height * 4);
    const std::string_view name = sample.name;
    const bool jpeg = sample.format == ImageFormat::Jpeg;
    const bool large = name == "large.png";
    for (unsigned y = 0; y < image.height; ++y) {
        for (unsigned x = 0; x < image.width; ++x) {
            // large.png is a nearest-neighbor enlargement of the 3x2 RGBA swatch.
            const unsigned i =
                large ? (2 * x + 1) * 3 / (2 * image.width) + 3 * (2 * y / image.height) : (x + 3 * y) % 6;
            Pixel pixel = colors[i];
            if (jpeg)
                pixel = colors[tiles[(y/8) * (image.width/8) + x/8] - '0'];
            if (name == "gray.png")
                pixel = {alpha[i],alpha[i],alpha[i],255};
            if (large || name == "rgba.png" || name.ends_with("32.bmp"))
                pixel[3] = alpha[i];
            if (name == "animated.gif" && i == 0)
                pixel = {0,0,0,0};
            if (order == PixelOrder::BGRA)
                std::swap(pixel[0], pixel[2]);
            for (unsigned c = 0; c < 4; ++c) {
                const int actual = image.pixels[4 * (y * image.width + x) + c];
                CHECK(std::abs(actual - pixel[c]) <= (jpeg && c < 3 ? 3 : 0));
            }
        }
    }
}

void verify_large_png() {
    constexpr Sample sample{"large.png", ImageFormat::Png, 512, 512};
    constexpr size_t bytes = sample.width * sample.height * 4;
    constexpr Pixel tail{1, 2, 3, 4};
    const auto data = load(sample.name);
    Bytes output(bytes + tail.size());
    std::ranges::copy(tail, output.begin() + bytes);
    for (auto order : {PixelOrder::RGBA, PixelOrder::BGRA}) {
        const DecodeLimits limits{.order = order};
        const auto image = decode(data, limits);
        CHECK(image);
        verify(*image, sample, order);
        for (size_t capacity : {bytes, output.size()}) {
            std::fill_n(output.begin(), bytes, 0xa5);
            const auto info = decode_into(data, std::span(output).first(capacity), limits);
            CHECK(info && info->width == sample.width && info->height == sample.height);
            CHECK(info->format == sample.format);
            CHECK(std::ranges::equal(std::span(output).first(bytes), image->pixels));
            CHECK(std::ranges::equal(std::span(output).subspan(bytes), tail));
        }
    }
}

int main() {
    verify_large_png();
    for (const auto& sample : samples) {
        const auto data = load(sample.name);
        std::fprintf(stderr,"%s\n",sample.name);
        for (auto order : {PixelOrder::RGBA,PixelOrder::BGRA}) {
            auto result = decode(data,{.required_format=sample.format,.order=order});
            CHECK(result);
            verify(*result,sample,order);
        }
        auto wrong = sample.format == ImageFormat::Png ? ImageFormat::Jpeg : ImageFormat::Png;
        CHECK(decode(data,{.required_format=wrong}) == std::unexpected(DecodeError::InvalidOrUnsupportedImage));
    }
    // Expected tile indices in display order, independent of the guest's coordinate transforms.
    constexpr const char* tiles[] = {"012345","210543","543210","345012","031425","304152","524130","251403"};
    for (auto name : {"baseline.jpg","progressive.jpg"}) {
        const auto data = load(name);
        for (uint8_t orientation = 1; orientation <= 8; ++orientation) {
            const auto jpeg = oriented(data,orientation);
            auto plain = decode(jpeg);
            CHECK(plain);
            Sample sample{name, ImageFormat::Jpeg,24,16};
            verify(*plain,sample,PixelOrder::RGBA);
            if (orientation >= 5) {
                std::swap(sample.width,sample.height);
                CHECK(!decode(jpeg,{.max_height=16,.apply_exif_orientation=true}));
            }
            auto rotated = decode(jpeg,{.apply_exif_orientation=true});
            CHECK(rotated);
            verify(*rotated,sample,PixelOrder::RGBA,tiles[orientation-1]);
        }
    }
    std::puts("Verified all pixels in 14 fixtures, both channel orders and 8 JPEG orientations");
}
