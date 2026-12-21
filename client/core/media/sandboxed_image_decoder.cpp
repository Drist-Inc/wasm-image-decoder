#include "media/sandboxed_image_decoder.hpp"

#include <driscord_img_decoder.h>
#include <wasm-rt-exceptions.h>
#include <wasm-rt-impl.h>
#include <wasm_image_decoder/decoder.hpp>

#include <utility>

namespace driscord::media {
    namespace {
        namespace decoder = wasm_image_decoder;

        // Only the runtime target exposes the guest trap self-test. Keep its owner outside the jump frame.
        int invoke_trap(w2c_driscord__img__decoder& instance, uint32_t kind) {
            const int trap = wasm_rt_impl_try();
            if (trap == WASM_RT_TRAP_NONE) {
                wasm2c_driscord__img__decoder_instantiate(&instance);
                (void) w2c_driscord__img__decoder_wasm_selftest_trap(&instance, kind);
                g_wasm_rt_jmp_buf.initialized = false;
            }
            return trap;
        }
    } // namespace

    std::expected<DecodedRgbaImage, DecodeError> decode_image_sandboxed(std::span<const uint8_t> bytes,
                                                                        const DecodeLimits& limits) {
        // Zero means no dimension or pixel cap in the Driscord API.
        constexpr auto unlimited = UINT32_MAX;
        auto image = decoder::decode(bytes,
                                     {
                                         .max_input_bytes = limits.max_input_bytes,
                                         .max_width = limits.max_width ? limits.max_width : unlimited,
                                         .max_height = limits.max_height ? limits.max_height : unlimited,
                                         .max_pixels = limits.max_pixels ? limits.max_pixels : unlimited,
                                         .max_memory_bytes = limits.max_memory_bytes,
                                         .required_format = static_cast<decoder::ImageFormat>(limits.required_format),
                                         .apply_exif_orientation = limits.apply_exif_orientation,
                                     });
        if (!image) {
            switch (image.error()) {
                case decoder::DecodeError::EmptyInput:
                    return std::unexpected(DecodeError::EmptyInput);
                case decoder::DecodeError::InputTooLarge:
                    return std::unexpected(DecodeError::InputTooLarge);
                case decoder::DecodeError::InvalidOrUnsupportedImage:
                case decoder::DecodeError::OutputTooSmall:
                    return std::unexpected(DecodeError::InvalidOrUnsupportedImage);
                case decoder::DecodeError::MemoryLimitExceeded:
                    return std::unexpected(DecodeError::MemoryLimitExceeded);
                case decoder::DecodeError::SandboxTrap:
                    return std::unexpected(DecodeError::SandboxTrap);
            }
            return std::unexpected(DecodeError::InvalidOrUnsupportedImage);
        }

        return DecodedRgbaImage{
            .width = static_cast<int>(image->width),
            .height = static_cast<int>(image->height),
            .format = static_cast<ImageFormat>(image->format),
            .rgba = std::move(image->pixels),
        };
    }

    int sandbox_selftest_trap(uint32_t kind) {
        wasm_rt_init();
        w2c_driscord__img__decoder instance{};
        const int trap = invoke_trap(instance, kind);
        wasm2c_driscord__img__decoder_free(&instance);
        wasm_rt_free();
        return trap;
    }

} // namespace driscord::media
