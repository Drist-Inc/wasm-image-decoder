#pragma once

#include "fixtures.hpp"
#include "sandbox.hpp"

inline void check_trap(unsigned kind) {
    wasm_image_decoder::detail::Sandbox sandbox;
    CHECK(!sandbox.run([&](auto* instance) {
        (void)w2c_driscord__img__decoder_wasm_selftest_trap(instance,kind);
    }));
    CHECK(wasm_rt_call_stack_depth==0);
#ifndef WASM_RT_TRAP_HANDLER
    CHECK(!g_wasm_rt_jmp_buf.initialized);
#endif
}
