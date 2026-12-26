#include "wasm_image_decoder/decoder.hpp"
#include "sandbox.hpp"

#include <algorithm>
#include <bit>
#include <cstring>
#include <new>

#if (defined(__x86_64__) || defined(_M_X64)) && (defined(__GNUC__) || defined(__clang__))
#include <immintrin.h>
#define WASM_IMG_X86_RTCD 1
#else
#define WASM_IMG_X86_RTCD 0
#endif

namespace wasm_image_decoder {
#ifdef WASM_RT_TRAP_HANDLER
namespace detail {
extern "C" [[noreturn]] void wasm_img_trap_throw(wasm_rt_trap_t code) { throw TrapSignal{code}; }
} // namespace detail
#endif
namespace {
static_assert(std::endian::native == std::endian::little, "Wasm byte copies require a little-endian host");

void copy_rgba_to_bgra_scalar(uint8_t* dst, const uint8_t* src, size_t size) {
    for (size_t i = 0; i < size; i += 4) {
        uint32_t px;
        std::memcpy(&px, src + i, sizeof(px));
        px = (px & 0xFF00FF00u) | ((px & 0x00FF0000u) >> 16) | ((px & 0x000000FFu) << 16);
        std::memcpy(dst + i, &px, sizeof(px));
    }
}

#if WASM_IMG_X86_RTCD
__attribute__((target("ssse3"))) void copy_rgba_to_bgra_ssse3(uint8_t* dst, const uint8_t* src, size_t size) {
    const __m128i mask = _mm_setr_epi8(2, 1, 0, 3, 6, 5, 4, 7, 10, 9, 8, 11, 14, 13, 12, 15);
    size_t i = 0;
    for (; i + 16 <= size; i += 16) {
        const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), _mm_shuffle_epi8(v, mask));
    }
    if (i < size)
        copy_rgba_to_bgra_scalar(dst + i, src + i, size - i);
}

__attribute__((target("avx2"))) void copy_rgba_to_bgra_avx2(uint8_t* dst, const uint8_t* src, size_t size) {
    const __m256i mask = _mm256_setr_epi8(
        2, 1, 0, 3, 6, 5, 4, 7, 10, 9, 8, 11, 14, 13, 12, 15,
        2, 1, 0, 3, 6, 5, 4, 7, 10, 9, 8, 11, 14, 13, 12, 15);
    size_t i = 0;
    for (; i + 64 <= size; i += 64) {
        const __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i));
        const __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 32));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_shuffle_epi8(v0, mask));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 32), _mm256_shuffle_epi8(v1, mask));
    }
    for (; i + 32 <= size; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_shuffle_epi8(v, mask));
    }
    if (i < size)
        copy_rgba_to_bgra_ssse3(dst + i, src + i, size - i);
}

using CopySwizzleFn = void (*)(uint8_t*, const uint8_t*, size_t);

CopySwizzleFn select_copy_swizzle() {
    if (__builtin_cpu_supports("avx2"))
        return &copy_rgba_to_bgra_avx2;
    if (__builtin_cpu_supports("ssse3"))
        return &copy_rgba_to_bgra_ssse3;
    return &copy_rgba_to_bgra_scalar;
}
#endif

void copy_rgba_to_bgra(uint8_t* dst, const uint8_t* src, size_t size) {
#if WASM_IMG_X86_RTCD
    static const CopySwizzleFn fn = select_copy_swizzle();
    fn(dst, src, size);
#else
    copy_rgba_to_bgra_scalar(dst, src, size);
#endif
}

struct ScrubGuard {
    detail::ReusableSandbox& sandbox;
    ~ScrubGuard() { sandbox.scrub_or_release(); }
};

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

    thread_local detail::ReusableSandbox sandbox;
    ScrubGuard scrub{sandbox};

    auto& memory = sandbox.memory();
    uint32_t result = 0;
    bool allocated = false;
    bool top_down = false;
    const auto length = static_cast<uint32_t>(input.size());
    const bool success = sandbox.run(limits.max_memory_bytes, [&](auto* instance) {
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
    const bool bgra = limits.order == PixelOrder::BGRA;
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
        if (bgra) {
            for (size_t y = 0; y < height; ++y)
                copy_rgba_to_bgra(output.data() + y * stride, source + (height - 1 - y) * stride, stride);
        } else {
            for (size_t y = 0; y < height; ++y)
                std::memcpy(output.data() + y * stride, source + (height - 1 - y) * stride, stride);
        }
    } else if (!owned) {
        if (bgra)
            copy_rgba_to_bgra(output.data(), source, size);
        else
            std::memcpy(output.data(), source, size);
    } else if (bgra) {
        copy_rgba_to_bgra(output.data(), output.data(), size);
    }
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
