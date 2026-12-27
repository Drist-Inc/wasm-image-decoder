# wasm-image-decoder

Standalone `wasm32-none` + `wasm2c` sandboxed image decoder (PNG, JPEG + EXIF orientation, GIF, BMP) with zero host imports, strict linear-memory bounds checking, zero-leak trap teardown, and a C++23 host wrapper (`wasm_image_decoder::wasm_image_decoder`).

## Security Properties

- **Zero host imports**: Verified statically by `tests/check_zero_imports.py` and `wasm-objdump` during regeneration. The generated `generated/driscord_img_decoder.h` takes no host import struct and cannot perform syscalls, filesystem I/O, or network I/O.
- **Explicit bounds & stack checks**: Built with `WASM_RT_USE_MMAP=0`, `WASM_RT_MEMCHECK_BOUNDS_CHECK=1`, and `WASM_RT_STACK_DEPTH_COUNT=1` so every linear-memory access and call-stack frame is checked portably across Linux, Windows, macOS, and Android without installing process-wide `SIGSEGV` handlers.
- **Zero-leak trap isolation**: Out-of-bounds access, stack exhaustion, divide-by-zero, or unreachable assertions trigger `wasm_rt_trap`, caught via `wasm_rt_impl_try`, tearing down the Wasm instance cleanly via RAII.
- **Sandbox reuse**: The decoder retains up to four instances with at most 4 MiB of linear memory each. Additional concurrent calls use temporary instances. Before reuse, the host clears all guest-visible pages, restores the initial data and stack pointer, and resets the visible memory to five 64 KiB pages. The guest can only access the cleared reserve through checked memory growth.
- **Decompression-bomb resistance**: Dimensions and pixel counts are validated before pixel allocation alongside configurable per-call memory limits (`DecodeLimits::max_memory_bytes`).

## Validation Suite

1. `check_zero_imports`: verifies zero host imports in `generated/driscord_img_decoder.h` and required `WASM_RT_*` hardening compile definitions.
2. `test_decoder_formats`: validates 14 real PNG (RGB/RGBA/grayscale/indexed/Adam7 interlaced, including a 512x512 output comparison for both APIs), JPEG (baseline/progressive + all 8 EXIF orientations), GIF (static/animated first frame), and BMP (24/32-bit, top-down/bottom-up) fixtures in both `RGBA` and `BGRA` pixel orders.
3. `test_guard_pages`: `mmap` + `mprotect(PROT_NONE)` guard-page harness around input and output buffers (6,240 alignment/truncation/read-only cases).
4. `test_fuzz_bombs`: decompression bombs (65535x65535 PNG/JPEG/GIF/BMP), memory cap enforcement, all prefix truncations (1,837 prefixes), 2,600 deterministic bit-flip mutations, and 200 repeated trap recoveries (verified under ASan+UBSan+LSan).
5. `test_threads` + `bench_decoder`: eight-worker decode and trap isolation, pool limits, cross-thread memory reset, and three-round median decode timings including 32x32 images after larger decodes.

## CMake FetchContent Usage

```cmake
include(FetchContent)

FetchContent_Declare(
    wasm_image_decoder
    GIT_REPOSITORY https://github.com/Drist-Inc/wasm-image-decoder.git
    GIT_TAG        main
)
FetchContent_MakeAvailable(wasm_image_decoder)

target_link_libraries(my_app PRIVATE wasm_image_decoder::wasm_image_decoder)
# Or link only the C11 runtime + generated module:
# target_link_libraries(my_app PRIVATE wasm_image_decoder::rt)
```

## Build and Test

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 12
ctest --test-dir build --output-on-failure --verbose
./build/bench_decoder

# Clang ASan + UBSan + LSan
cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DWASM_IMG_ENABLE_SANITIZERS=ON -DWASM_IMG_BUILD_BENCH=OFF
cmake --build build-asan -j 12
ctest --test-dir build-asan --output-on-failure --verbose

# Clang TSan
cmake -S . -B build-tsan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DWASM_IMG_ENABLE_TSAN=ON -DWASM_IMG_BUILD_BENCH=OFF
cmake --build build-tsan -j 12
ctest --test-dir build-tsan --output-on-failure --verbose
```

## Regenerating `generated/driscord_img_decoder.{c,h}`

The pre-generated C files and WABT runtime are committed so standard CMake builds run 100% offline. Rebuilding from `guest/wasm_decoder.c` requires Clang with the `wasm32` target (`clang --target=wasm32`) plus WABT 1.0.42+ (`wasm2c` and `wasm-objdump`, overridable via `WASM2C` and `WASM_OBJDUMP`):

```sh
WASM2C=/path/to/wasm2c ./scripts/build_wasm_image_decoder.sh
```

## License

See `LICENSE` (project code, `stb_image`, and WABT `wasm-rt` notices).
