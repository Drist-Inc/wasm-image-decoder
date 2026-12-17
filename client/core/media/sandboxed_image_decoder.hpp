#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace driscord::media {

    enum class ImageFormat : uint32_t
    {
        Any = 0,
        Jpeg = 1,
        Png = 2,
        Gif = 3,
        Bmp = 4,
    };

    enum class DecodeError
    {
        EmptyInput,
        InputTooLarge,
        InvalidOrUnsupportedImage,
        MemoryLimitExceeded,
        SandboxTrap,
    };

    struct DecodeLimits {
        size_t max_input_bytes = 16 * 1024 * 1024;
        uint32_t max_width = 4096;
        uint32_t max_height = 4096;
        uint32_t max_pixels = 16 * 1024 * 1024;
        uint32_t max_memory_bytes = 64 * 1024 * 1024;
        ImageFormat required_format = ImageFormat::Any;
        bool apply_exif_orientation = false;
    };

    struct DecodedRgbaImage {
        int width = 0;
        int height = 0;
        ImageFormat format = ImageFormat::Any;
        std::vector<uint8_t> rgba;
    };

    std::expected<DecodedRgbaImage, DecodeError> decode_image_sandboxed(std::span<const uint8_t> bytes,
                                                                        const DecodeLimits& limits = {});

    int sandbox_selftest_trap(uint32_t kind);

} // namespace driscord::media
