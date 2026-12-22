"""Check the wasm2c ABI, generated checks and effective CMake definitions."""

from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[1]
module = root / "generated" / "driscord_img_decoder"
header = module.with_suffix(".h").read_text()
source = module.with_suffix(".c").read_text()


def require(condition, message):
    if not condition:
        raise SystemExit(message)


params = re.findall(r"wasm2c_driscord__img__decoder_instantiate\s*\(([^)]*)\)", header)
require(not re.search("import", header, re.I), "unexpected host import in header")
require(len(params) == 1 and re.fullmatch(r"\s*w2c_driscord__img__decoder\s*\*\s*", params[0]),
        "instantiation must take only an instance pointer")

if len(sys.argv) > 1:
    flags = sys.argv[1].split(";")
else:
    cmake = (root / "CMakeLists.txt").read_text()
    block = re.search(r"target_compile_definitions\(wasm_image_decoder_rt PUBLIC([^)]*)\)", cmake)
    require(block, "missing runtime definitions")
    flags = block[1].split()

for flag in ("WASM_RT_USE_MMAP=0", "WASM_RT_MEMCHECK_BOUNDS_CHECK=1", "WASM_RT_STACK_DEPTH_COUNT=1"):
    key = flag.split("=")[0]
    require([f for f in flags if f.split("=")[0] == key] == [flag], f"expected {flag}")

require("++wasm_rt_call_stack_depth > WASM_RT_MAX_CALL_STACK_DEPTH" in source
        and "TRAP(EXHAUSTION);" in source and "FUNC_PROLOGUE;" in source, "missing stack checks")
require("a + (uint64_t)sizeof(t) > mem->size" in source and "TRAP(OOB);" in source
        and "MEMCHECK_DEFAULT32(mem, wasm_rt_local_memory_size, addr, mem_type);" in source,
        "missing linear memory checks")
require("wasm_rt_allocate_memory(&instance->w2c_memory, 16, 1024, 0, 65536);" in source,
        "unexpected module memory limits")
print("No imports, explicit bounds and stack checks, 16 to 1024 pages")
