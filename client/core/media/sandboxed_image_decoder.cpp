#include "media/sandboxed_image_decoder.hpp"

#include "driscord_img_decoder.h"
#include "wasm-rt-exceptions.h"
#include "wasm-rt-impl.h"

#include <cstring>
#include <limits>
#include <mutex>

namespace driscord::media {
    namespace {
        constexpr uint32_t kDecodedHeaderBytes = 16;

        void ensure_wasm_runtime_initialized() {
            static std::once_flag once;
            std::call_once(once, [] { wasm_rt_init(); });
        }

        struct SandboxGuard {
            w2c_driscord__img__decoder inst{};
            bool initialized = false;

            ~SandboxGuard() {
                if (initialized)
                    wasm2c_driscord__img__decoder_free(&inst);
            }
        };

        uint32_t read_le32(const uint8_t* p) {
            return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                   (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
        }

        wasm_rt_trap_t invoke_wasm_decode(w2c_driscord__img__decoder* inst,
                                          bool* initialized,
                                          const uint8_t* data,
                                          uint32_t len,
                                          const DecodeLimits& limits,
                                          uint32_t* out_ptr,
                                          bool* alloc_failed) {
            *out_ptr = 0;
            *alloc_failed = false;

            const auto trap = static_cast<wasm_rt_trap_t>(wasm_rt_impl_try());
            if (trap != WASM_RT_TRAP_NONE)
                return trap;

            wasm2c_driscord__img__decoder_instantiate(inst);
            *initialized = true;

            w2c_driscord__img__decoder_wasm_set_memory_limit(inst, limits.max_memory_bytes);

            const uint32_t guest_in = w2c_driscord__img__decoder_wasm_alloc(inst, len);
            if (guest_in == 0) {
                *alloc_failed = true;
                return WASM_RT_TRAP_NONE;
            }

            wasm_rt_memory_t* mem = w2c_driscord__img__decoder_memory(inst);
            if (!mem || !mem->data || static_cast<uint64_t>(guest_in) + len > mem->size) {
                *alloc_failed = true;
                return WASM_RT_TRAP_NONE;
            }
            std::memcpy(mem->data + guest_in, data, len);

            *out_ptr = w2c_driscord__img__decoder_wasm_decode(inst,
                                                              guest_in,
                                                              len,
                                                              limits.max_width,
                                                              limits.max_height,
                                                              limits.max_pixels,
                                                              static_cast<uint32_t>(limits.required_format),
                                                              limits.apply_exif_orientation ? 1u : 0u);
            return WASM_RT_TRAP_NONE;
        }

        wasm_rt_trap_t invoke_wasm_selftest_trap(w2c_driscord__img__decoder* inst, bool* initialized, uint32_t kind) {
            const auto trap = static_cast<wasm_rt_trap_t>(wasm_rt_impl_try());
            if (trap != WASM_RT_TRAP_NONE)
                return trap;

            wasm2c_driscord__img__decoder_instantiate(inst);
            *initialized = true;
            (void) w2c_driscord__img__decoder_wasm_selftest_trap(inst, kind);
            return WASM_RT_TRAP_NONE;
        }
    } // namespace

    std::expected<DecodedRgbaImage, DecodeError> decode_image_sandboxed(std::span<const uint8_t> bytes,
                                                                        const DecodeLimits& limits) {
        if (bytes.empty())
            return std::unexpected(DecodeError::EmptyInput);
        if (bytes.size() > limits.max_input_bytes ||
            bytes.size() > static_cast<size_t>(std::numeric_limits<int32_t>::max()))
            return std::unexpected(DecodeError::InputTooLarge);

        ensure_wasm_runtime_initialized();

        SandboxGuard guard;
        uint32_t out_ptr = 0;
        bool alloc_failed = false;

        const wasm_rt_trap_t trap = invoke_wasm_decode(&guard.inst,
                                                       &guard.initialized,
                                                       bytes.data(),
                                                       static_cast<uint32_t>(bytes.size()),
                                                       limits,
                                                       &out_ptr,
                                                       &alloc_failed);
        if (trap != WASM_RT_TRAP_NONE)
            return std::unexpected(DecodeError::SandboxTrap);
        if (alloc_failed)
            return std::unexpected(DecodeError::MemoryLimitExceeded);
        if (out_ptr == 0)
            return std::unexpected(DecodeError::InvalidOrUnsupportedImage);

        // Host-side defense-in-depth validation of guest linear-memory output.
        wasm_rt_memory_t* mem = w2c_driscord__img__decoder_memory(&guard.inst);
        if (!mem || !mem->data || static_cast<uint64_t>(out_ptr) + kDecodedHeaderBytes > mem->size)
            return std::unexpected(DecodeError::InvalidOrUnsupportedImage);

        const uint8_t* hdr = mem->data + out_ptr;
        const uint32_t width = read_le32(hdr + 0);
        const uint32_t height = read_le32(hdr + 4);
        const uint32_t format_raw = read_le32(hdr + 8);

        if (width == 0 || height == 0)
            return std::unexpected(DecodeError::InvalidOrUnsupportedImage);
        if (limits.max_width > 0 && width > limits.max_width)
            return std::unexpected(DecodeError::InvalidOrUnsupportedImage);
        if (limits.max_height > 0 && height > limits.max_height)
            return std::unexpected(DecodeError::InvalidOrUnsupportedImage);

        const uint64_t pixels = static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
        if (limits.max_pixels > 0 && pixels > limits.max_pixels)
            return std::unexpected(DecodeError::InvalidOrUnsupportedImage);

        const uint64_t rgba_bytes = pixels * 4u;
        if (static_cast<uint64_t>(out_ptr) + kDecodedHeaderBytes + rgba_bytes > mem->size)
            return std::unexpected(DecodeError::InvalidOrUnsupportedImage);

        if (width > static_cast<uint32_t>(std::numeric_limits<int>::max()) ||
            height > static_cast<uint32_t>(std::numeric_limits<int>::max()))
            return std::unexpected(DecodeError::InvalidOrUnsupportedImage);

        DecodedRgbaImage result;
        result.width = static_cast<int>(width);
        result.height = static_cast<int>(height);
        result.format = static_cast<ImageFormat>(format_raw);
        result.rgba.resize(static_cast<size_t>(rgba_bytes));
        std::memcpy(result.rgba.data(), hdr + kDecodedHeaderBytes, static_cast<size_t>(rgba_bytes));
        return result;
    }

    int sandbox_selftest_trap(uint32_t kind) {
        ensure_wasm_runtime_initialized();
        SandboxGuard guard;
        return static_cast<int>(invoke_wasm_selftest_trap(&guard.inst, &guard.initialized, kind));
    }

} // namespace driscord::media
