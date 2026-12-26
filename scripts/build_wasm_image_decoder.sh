#!/usr/bin/env bash
set -euo pipefail

# Reproducibly compiles guest/wasm_decoder.c
# into a pure wasm32-none module (0 host imports) and translates it to portable C
# via WABT wasm2c.
#
# Usage:
#   WASM2C=/path/to/wasm2c ./scripts/build_wasm_image_decoder.sh

DECODER_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
GUEST_SRC="${DECODER_DIR}/guest/wasm_decoder.c"
OUT_DIR="${DECODER_DIR}/generated"
WASM2C="${WASM2C:-$(command -v wasm2c || true)}"
WASM_OBJDUMP="${WASM_OBJDUMP:-$(command -v wasm-objdump || true)}"

if [[ -z "${WASM2C}" || ! -x "${WASM2C}" ]]; then
    echo "error: wasm2c not found; set WASM2C=/path/to/wasm2c (WABT 1.0.42+)" >&2
    exit 1
fi

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "${TMP_DIR}"' EXIT
WASM_OUT="${TMP_DIR}/driscord_img_decoder.wasm"

echo "[1/3] Compiling pure wasm32-none decoder..."
clang \
    --target=wasm32 \
    -nostdlib \
    -O3 \
    -fno-exceptions \
    -mcpu=mvp \
    -msimd128 \
    -mbulk-memory \
    -msign-ext \
    -mnontrapping-fptoint \
    -Wl,--no-entry \
    -Wl,--strip-all \
    -Wl,--initial-memory=1048576 \
    -Wl,--max-memory=67108864 \
    -Wl,-z,stack-size=262144 \
    -I"${DECODER_DIR}/guest" \
    -I"${DECODER_DIR}/guest/sysroot" \
    -o "${WASM_OUT}" \
    "${GUEST_SRC}"

echo "[2/3] Verifying zero host imports..."
if [[ -z "${WASM_OBJDUMP}" || ! -x "${WASM_OBJDUMP}" ]]; then
    echo "error: wasm-objdump required" >&2
    exit 1
fi
"${WASM_OBJDUMP}" -x "${WASM_OUT}" > "${TMP_DIR}/sections"
if grep -q "^Import" "${TMP_DIR}/sections"; then
    echo "error: unexpected host imports" >&2
    exit 1
fi

echo "[3/3] Translating wasm -> C via wasm2c..."
mkdir -p "${OUT_DIR}"
"${WASM2C}" \
    --module-name=driscord_img_decoder \
    -o "${TMP_DIR}/driscord_img_decoder.c" \
    "${WASM_OUT}"

if grep -in "import" "${TMP_DIR}/driscord_img_decoder.h"; then
    echo "error: unexpected imports in generated header" >&2
    exit 1
fi
# Enable register-cached local memory base/size under WASM_RT_USE_MMAP=0 by also refreshing
# wasm_rt_local_memory_base at every wasm2c RefreshLocalMemorySize() site (call/call_indirect/memory.grow).
python3 - "${TMP_DIR}/driscord_img_decoder.c" <<'PY'
import pathlib, re, sys

path = pathlib.Path(sys.argv[1])
text = path.read_text()

old_guard = "#if WASM_RT_USE_LOCAL_MEMORY_BASE_SIZE && WASM_RT_USE_MMAP && \\\n    IS_SINGLE_UNSHARED_DEFAULT32_MEMORY && !WABT_BIG_ENDIAN"
new_guard = "#if WASM_RT_USE_LOCAL_MEMORY_BASE_SIZE && \\\n    IS_SINGLE_UNSHARED_DEFAULT32_MEMORY && !WABT_BIG_ENDIAN"
assert old_guard in text, "expected local memory base/size guard"
text = text.replace(old_guard, new_guard, 1)

old_decl = "uint8_t* const wasm_rt_local_memory_base = (&instance->w2c_memory)->data;"
new_decl = "uint8_t* wasm_rt_local_memory_base = (&instance->w2c_memory)->data;"
assert old_decl in text, "expected local memory base declaration"
text = text.replace(old_decl, new_decl)

text, count = re.subn(
    r"^([ \t]*)wasm_rt_local_memory_size = \(&instance->w2c_memory\)->size;$",
    r"\1wasm_rt_local_memory_base = (&instance->w2c_memory)->data; wasm_rt_local_memory_size = (&instance->w2c_memory)->size;",
    text,
    flags=re.MULTILINE,
)
assert count > 0, "expected local memory size refresh sites"

path.write_text(text)
PY
for file in driscord_img_decoder.c driscord_img_decoder.h; do
    sed 's/[[:blank:]]*$//' "${TMP_DIR}/${file}" > "${OUT_DIR}/${file}"
done
