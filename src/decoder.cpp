#include "wasm_image_decoder/decoder.hpp"
#include "sandbox.hpp"

#include <algorithm>
#include <bit>
#include <cstring>
#include <new>

namespace wasm_image_decoder {
#ifdef WASM_RT_TRAP_HANDLER
namespace detail {
extern "C" [[noreturn]] void wasm_img_trap_throw(wasm_rt_trap_t code) { throw TrapSignal{code}; }
} // namespace detail
#endif
namespace {
static_assert(std::endian::native == std::endian::little, "Wasm byte copies require a little-endian host");

std::expected<ImageInfo, DecodeError> decode_impl(std::span<const uint8_t> input, const DecodeLimits& limits,
                                                std::span<uint8_t> output, std::vector<uint8_t>* owned) {
    using enum DecodeError;
    if (input.empty())
        return std::unexpected(EmptyInput);
    if (input.size() > limits.max_input_bytes || input.size() > INT32_MAX)
        return std::unexpected(InputTooLarge);
    if (limits.max_memory_bytes < 1024 * 1024 || input.size() > limits.max_memory_bytes)
        return std::unexpected(MemoryLimitExceeded);
    if (!limits.max_width || !limits.max_height || !limits.max_pixels)
        return std::unexpected(InvalidOrUnsupportedImage);

    detail::Sandbox sandbox;
    auto& memory = sandbox.memory();
    uint32_t result = 0;
    bool allocated = false;
    bool top_down = false;
    const auto length = static_cast<uint32_t>(input.size());
    const bool success = sandbox.run([&](auto* instance) {
        memory.max_pages = std::min<uint64_t>(memory.max_pages, limits.max_memory_bytes / memory.page_size);
        w2c_driscord__img__decoder_wasm_set_memory_limit(instance, limits.max_memory_bytes);
        const uint32_t offset = w2c_driscord__img__decoder_wasm_alloc(instance, length);
        if (!offset || uint64_t(offset) + length > memory.size)
            return;
        allocated = true;
        auto* data = memory.data + offset;
        std::memcpy(data, input.data(), length);
        // stb's BMP probe reports signed heights. Normalize the private DIB copy and undo the row flip.
        if (length >= 26 && data[0] == 'B' && data[1] == 'M' && data[14] >= 40 && (data[25] & 0x80)) {
            uint32_t height;
            std::memcpy(&height, data + 22, sizeof(height));
            height = 0u - height;
            std::memcpy(data + 22, &height, sizeof(height));
            top_down = true;
        }
        result = w2c_driscord__img__decoder_wasm_decode(
            instance, offset, length, limits.max_width, limits.max_height, limits.max_pixels,
            static_cast<uint32_t>(limits.required_format), limits.apply_exif_orientation);
    });
    if (!success)
        return std::unexpected(SandboxTrap);
    if (!allocated || memory.size > limits.max_memory_bytes)
        return std::unexpected(MemoryLimitExceeded);

    // Reacquire data after possible memory growth and validate the entire guest record.
    uint32_t header[4];
    const uint64_t start = uint64_t(result) + sizeof(header);
    if (!result || start > memory.size)
        return std::unexpected(InvalidOrUnsupportedImage);
    std::memcpy(header, memory.data + result, sizeof(header));
    const auto [width, height, raw_format, reserved] = header;
    const auto format = static_cast<ImageFormat>(raw_format);
    const uint64_t pixels = uint64_t(width) * height;
    if (!width || !height || width > limits.max_width || height > limits.max_height ||
        pixels > limits.max_pixels || pixels > (memory.size - start) / 4 || reserved ||
        format < ImageFormat::Jpeg || format > ImageFormat::Bmp ||
        (limits.required_format != ImageFormat::Any && format != limits.required_format))
        return std::unexpected(InvalidOrUnsupportedImage);

    const auto size = static_cast<size_t>(pixels * 4);
    const auto* source = memory.data + start;
    if (owned) {
        try {
            if (top_down)
                owned->resize(size);
            else
                owned->assign(source, source + size);
        } catch (const std::bad_alloc&) {
            return std::unexpected(MemoryLimitExceeded);
        }
        output = *owned;
    }
    if (output.size() < size)
        return std::unexpected(OutputTooSmall);
    if (top_down) {
        const size_t stride = size / height;
        for (size_t y = 0; y < height; ++y)
            std::memcpy(output.data() + y * stride, source + (height - 1 - y) * stride, stride);
    } else if (!owned) {
        std::memcpy(output.data(), source, size);
    }
    if (limits.order == PixelOrder::BGRA)
        for (size_t i = 0; i < size; i += 4)
            std::swap(output[i], output[i + 2]);
    return ImageInfo{width, height, format};
}
} // namespace

std::expected<Image, DecodeError> decode(std::span<const uint8_t> input, const DecodeLimits& limits) {
    std::vector<uint8_t> pixels;
    auto info = decode_impl(input, limits, {}, &pixels);
    if (!info)
        return std::unexpected(info.error());
    return Image{*info, std::move(pixels)};
}

std::expected<ImageInfo, DecodeError> decode_into(std::span<const uint8_t> input, std::span<uint8_t> output,
                                                 const DecodeLimits& limits) {
    return decode_impl(input, limits, output, nullptr);
}
} // namespace wasm_image_decoder
