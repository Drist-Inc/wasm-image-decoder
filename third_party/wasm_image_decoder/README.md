# Sandboxed Image Decoder (`wasm32-none` + `wasm2c`)

Inspired by [`pg83/decode`](https://github.com/impulse-desktop/decode), this module
compiles a pure freestanding `wasm32-none` image decoder (PNG, JPEG, GIF, BMP +
JPEG EXIF orientation) to WebAssembly with **zero host imports**, then translates
the `.wasm` binary to portable C via WABT's `wasm2c`.

## Security Properties

- **Zero host imports**: Verified by `wasm-objdump` during generation; the generated
  header `generated/driscord_img_decoder.h` takes no host import struct at all. The
  decoder cannot perform syscalls, filesystem I/O, network I/O, or call host code.
- **Strict linear-memory bounds**: Compiled with `WASM_RT_USE_MMAP=0`,
  `WASM_RT_MEMCHECK_BOUNDS_CHECK=1`, and `WASM_RT_STACK_DEPTH_COUNT=1`. Every load
  and store inside the decoder is bounds-checked against the instance's Wasm linear
  memory (hard module cap: 64 MiB; configurable per-call soft cap via
  `wasm_set_memory_limit`).
- **Trap isolation & zero-leak teardown**: Any out-of-bounds access, unreachable
  assertion, divide-by-zero, or stack exhaustion triggers a `wasm_rt_trap` caught
  via `wasm_rt_impl_try`, tearing down the instance cleanly via RAII without
  crashing the host or leaking linear memory.
- **Decompression-bomb resistance**: Dimensions and pixel counts are validated via
  header-only `stbi_info_from_memory` before allocating any pixel buffer, and
  enforced alongside linear-memory page caps.

## Offline Reproducible Build

The pre-generated C files (`generated/driscord_img_decoder.{c,h}`) and WABT 1.0.42
runtime (`wasm-rt/`) are committed so CMake builds require only the standard host
C compiler (no `wasm2c` or `wasm-ld` needed in CI).

To regenerate from `guest/wasm_decoder.c`:

```sh
WASM2C=/path/to/wasm2c ./scripts/build_wasm_image_decoder.sh
```
