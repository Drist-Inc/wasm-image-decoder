#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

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

// Thread-local reusable sandbox that avoids per-decode calloc/munmap page-fault churn while
// preserving full trap isolation, memory limits, and clean-room linear memory between calls.
class ReusableSandbox {
  public:
    static constexpr std::uint32_t kRetainMaxBytes = 16u * 1024u * 1024u;

    ReusableSandbox() = default;
    ReusableSandbox(const ReusableSandbox&) = delete;
    ReusableSandbox& operator=(const ReusableSandbox&) = delete;
    ~ReusableSandbox() {
        destroy_instance();
        if (rt_initialized_) {
            wasm_rt_free();
            rt_initialized_ = false;
        }
    }

    void destroy_instance() {
        if (instantiated_) {
            wasm2c_driscord__img__decoder_free(&instance_);
            instance_ = {};
            instantiated_ = false;
            data_snapshot_.clear();
            heap_base_ = 0;
            initial_g0_ = 0;
            initial_max_pages_ = 0;
        }
    }

    // Scrubs linear memory back to clean initial state (or destroys the instance if oversized).
    void scrub_or_release() {
        if (!instantiated_)
            return;
        auto& mem = instance_.w2c_memory;
        if (!mem.data || mem.size > kRetainMaxBytes || mem.size < heap_base_) {
            destroy_instance();
            return;
        }
        // Zero all linear memory so no stack or heap bytes from a prior image can ever leak.
        std::memset(mem.data, 0, mem.size);
        std::memcpy(mem.data + initial_g0_, data_snapshot_.data(), data_snapshot_.size());
        instance_.w2c_g0 = initial_g0_;
        mem.max_pages = initial_max_pages_;
    }

    // Runs `call` inside a trap-protected sandbox. On any trap, destroys the instance immediately
    // so a trapped execution can never contaminate subsequent decodes.
    bool run(std::uint32_t max_memory_bytes, auto call) {
        if (!rt_initialized_) {
            wasm_rt_init();
            rt_initialized_ = true;
        }
        if (instantiated_ && instance_.w2c_memory.size > max_memory_bytes)
            destroy_instance();

        if (!instantiated_) {
            if (!run_trapped([&] {
                    wasm2c_driscord__img__decoder_instantiate(&instance_);
                    heap_base_ = w2c_driscord__img__decoder_wasm_heap_base(&instance_);
                })) {
                wasm2c_driscord__img__decoder_free(&instance_);
                instance_ = {};
                heap_base_ = 0;
                return false;
            }
            instantiated_ = true;
            capture_initial_state();
        }

        if (!run_trapped([&] { call(&instance_); })) {
            destroy_instance();
            return false;
        }
        return true;
    }

    wasm_rt_memory_t& memory() { return instance_.w2c_memory; }

  private:
    static bool run_trapped(auto fn) {
        WASM_RT_SAVE_STACK_DEPTH();
#ifdef WASM_RT_TRAP_HANDLER
        try {
            fn();
            return true;
        } catch (const TrapSignal&) {
            return false;
        }
#else
        g_wasm_rt_jmp_buf.initialized = true;
        if (WASM_RT_SETJMP_TRAP_SETBUF(g_wasm_rt_jmp_buf.buffer))
            return false;
        fn();
        g_wasm_rt_jmp_buf.initialized = false;
        return true;
#endif
    }

    void capture_initial_state() {
        auto& mem = instance_.w2c_memory;
        initial_g0_ = instance_.w2c_g0;
        initial_max_pages_ = mem.max_pages;
        if (heap_base_ > initial_g0_ && heap_base_ <= mem.size) {
            data_snapshot_.assign(mem.data + initial_g0_, mem.data + heap_base_);
        } else {
            data_snapshot_.clear();
        }
    }

    w2c_driscord__img__decoder instance_{};
    bool rt_initialized_ = false;
    bool instantiated_ = false;
    std::uint32_t initial_g0_ = 0;
    std::uint32_t heap_base_ = 0;
    std::uint64_t initial_max_pages_ = 0;
    std::vector<std::uint8_t> data_snapshot_;
};

} // namespace wasm_image_decoder::detail
