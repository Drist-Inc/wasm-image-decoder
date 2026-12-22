#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wasm_image_decoder {

enum class ImageFormat : std::uint32_t { Any, Jpeg, Png, Gif, Bmp };
enum class PixelOrder { RGBA, BGRA };
enum class DecodeError {
    EmptyInput,
    InputTooLarge,
    InvalidOrUnsupportedImage,
    MemoryLimitExceeded,
    SandboxTrap,
    OutputTooSmall
};

struct DecodeLimits {
    std::size_t max_input_bytes = 16 * 1024 * 1024;
    std::uint32_t max_width = 4096;
    std::uint32_t max_height = 4096;
    std::uint32_t max_pixels = 4096 * 4096;
    std::uint32_t max_memory_bytes = 64 * 1024 * 1024;
    ImageFormat required_format = ImageFormat::Any;
    bool apply_exif_orientation = false;
    PixelOrder order = PixelOrder::RGBA;
};

struct ImageInfo {
    std::uint32_t width;
    std::uint32_t height;
    ImageFormat format;
};

struct Image : ImageInfo {
    std::vector<std::uint8_t> pixels;
};

[[nodiscard]] std::expected<Image, DecodeError> decode(std::span<const std::uint8_t> input,
                                                      const DecodeLimits& limits = {});

// Writes exactly width * height * 4 bytes on success. Leaves output untouched on error.
[[nodiscard]] std::expected<ImageInfo, DecodeError> decode_into(std::span<const std::uint8_t> input,
                                                               std::span<std::uint8_t> output,
                                                               const DecodeLimits& limits = {});
} // namespace wasm_image_decoder
