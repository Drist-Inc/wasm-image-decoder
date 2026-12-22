#pragma once

#include "driscord_img_decoder.h"
#include "wasm-rt-impl.h"

static_assert(!WASM_RT_USE_MMAP && WASM_RT_MEMCHECK_BOUNDS_CHECK && WASM_RT_STACK_DEPTH_COUNT);
static_assert(!WASM_RT_INSTALL_SIGNAL_HANDLER && !WASM_RT_USE_SEGUE);

namespace wasm_image_decoder::detail {

#ifdef WASM_RT_TRAP_HANDLER
struct TrapSignal {
    wasm_rt_trap_t code;
};
extern "C" [[noreturn]] void wasm_img_trap_throw(wasm_rt_trap_t code);
#endif

class Sandbox {
  public:
    Sandbox() {
        // With signal handlers and Segue disabled, initialization is thread-local.
        wasm_rt_init();
    }
    Sandbox(const Sandbox&) = delete;
    Sandbox& operator=(const Sandbox&) = delete;
    ~Sandbox() {
        wasm2c_driscord__img__decoder_free(&instance);
        wasm_rt_free();
    }

    // The owner lives in the caller, outside the jump frame. Only trivial locals may cross a trap.
    bool run(auto call) {
        WASM_RT_SAVE_STACK_DEPTH();
#ifdef WASM_RT_TRAP_HANDLER
        try {
            wasm2c_driscord__img__decoder_instantiate(&instance);
            call(&instance);
            return true;
        } catch (const TrapSignal&) {
            return false;
        }
#else
        g_wasm_rt_jmp_buf.initialized = true;
        if (WASM_RT_SETJMP_TRAP_SETBUF(g_wasm_rt_jmp_buf.buffer))
            return false;
        wasm2c_driscord__img__decoder_instantiate(&instance);
        call(&instance);
        g_wasm_rt_jmp_buf.initialized = false;
        return true;
#endif
    }

    wasm_rt_memory_t& memory() { return instance.w2c_memory; }

  private:
    w2c_driscord__img__decoder instance{};
};

} // namespace wasm_image_decoder::detail
