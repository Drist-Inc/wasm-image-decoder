# Pure wasm32-none + wasm2c sandboxed image decoder runtime & generated C module.
# Builds 100% offline with the standard host C compiler (zero wasm2c/clang-wasm
# dependency at CMake build time). To regenerate generated/driscord_img_decoder.{c,h},
# run scripts/build_wasm_image_decoder.sh.

add_library(driscord_wasm_image_decoder_rt STATIC
    wasm-rt/wasm-rt-impl.c
    wasm-rt/wasm-rt-mem-impl.c
    wasm-rt/wasm-rt-exceptions-impl.c
    generated/driscord_img_decoder.c
)

target_include_directories(driscord_wasm_image_decoder_rt PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/wasm-rt"
    "${CMAKE_CURRENT_SOURCE_DIR}/generated"
)

# Enforce explicit software bounds checks on every Wasm memory load/store and
# call-stack depth accounting instead of global SIGSEGV guard-page signal handlers.
# This avoids signal handler conflicts with Qt, CEF, WebRTC, and ASan/UBSan/TSan,
# and works identically across Linux, macOS, Windows, and Android.
target_compile_definitions(driscord_wasm_image_decoder_rt PUBLIC
    WASM_RT_USE_MMAP=0
    WASM_RT_MEMCHECK_BOUNDS_CHECK=1
    WASM_RT_STACK_DEPTH_COUNT=1
)

if(MSVC)
    target_compile_options(driscord_wasm_image_decoder_rt PRIVATE /w)
else()
    target_compile_options(driscord_wasm_image_decoder_rt PRIVATE -w)
endif()

# Under UBSan, wasm2c's generated wrapping shifts/casts are well-defined in Wasm
# semantics; disable UBSan on the generated C translation unit if enabled globally.
if(DRISCORD_SANITIZE MATCHES "undefined")
    target_compile_options(driscord_wasm_image_decoder_rt PRIVATE -fno-sanitize=undefined)
endif()

set_target_properties(driscord_wasm_image_decoder_rt PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)
