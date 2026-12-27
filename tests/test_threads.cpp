#include "traps.hpp"
#include <algorithm>
#include <barrier>
#include <thread>

using namespace fixtures;

void check_pool_size() {
    std::array<detail::SandboxLease, 8> leases;
    size_t retained = 0;
    for (auto& lease : leases) {
        const auto& mem = lease.get().memory();
        if (mem.data) {
            CHECK(mem.data_end - mem.data <= 4 * 1024 * 1024);
            ++retained;
        }
    }
    CHECK(retained == 4);
}

void check_reset() {
    constexpr uint32_t cap = 4 * 1024 * 1024;
    CHECK(decode(square_bmp(640)));
    uint8_t* backing = nullptr;
    {
        detail::SandboxLease lease;
        auto& sandbox = lease.get();
        CHECK(sandbox.memory().data);
        CHECK(sandbox.run(cap, [&](auto* instance) {
            auto& mem = instance->w2c_memory;
            CHECK(mem.data_end - mem.data > 3 * 1024 * 1024);
            CHECK(mem.size == 5 * mem.page_size);
            mem.max_pages = cap / mem.page_size;
            CHECK(wasm_rt_grow_memory(&mem, mem.max_pages - mem.pages) == 5);
            CHECK(mem.size == cap);
            backing = mem.data;
            // Include the stack, allocator metadata and final byte outside any allocation.
            std::memset(mem.data, 0xa5, mem.size);
            instance->w2c_g0 = 0;
        }));
    }

    std::jthread([&] {
        detail::Sandbox pristine;
        CHECK(pristine.run([](auto*) {}));
        detail::SandboxLease lease;
        CHECK(lease.get().memory().data == backing);
        CHECK(lease.get().run(cap, [&](auto* instance) {
            auto& mem = instance->w2c_memory;
            const auto& clean = pristine.memory();
            CHECK(instance->w2c_g0 == 4 * mem.page_size);
            CHECK(mem.size == clean.size && mem.pages == clean.pages && mem.max_pages == clean.max_pages);
            CHECK(std::memcmp(mem.data, clean.data, mem.size) == 0);
            CHECK(wasm_rt_grow_memory(&mem, cap / mem.page_size - mem.pages) == clean.pages);
            CHECK(mem.data == backing && mem.size == cap);
            CHECK(std::all_of(mem.data + clean.size, mem.data + mem.size, [](uint8_t b) { return b == 0; }));
        }));
    }).join();

    CHECK(decode(square_bmp(32)));
    CHECK(decode(square_bmp(1024)));
    detail::SandboxLease lease;
    CHECK(!lease.get().memory().data);
}

int main() {
    std::array<Bytes, 8> encoded;
    for (size_t i = 0; i < encoded.size(); ++i)
        encoded[i] = load(samples[i].name);

    std::barrier start(8);
    std::array<std::jthread, 8> workers;
    for (size_t t = 0; t < workers.size(); ++t) {
        workers[t] = std::jthread([&, t] {
            start.arrive_and_wait();
            const auto& data = encoded[t];
            auto reference = decode(data);
            CHECK(reference && reference->format == samples[t].format);
            CHECK(reference->width == samples[t].width && reference->height == samples[t].height);
            auto bgra = reference->pixels;
            for (size_t i = 0; i < bgra.size(); i += 4)
                std::swap(bgra[i], bgra[i + 2]);
            for (unsigned i = 0; i < 100; ++i) {
                check_trap(1 + (t + i) % 3);
                CHECK(!decode(data, {.max_pixels = 1}));
                auto image = decode(data, {.max_memory_bytes = uint32_t(1 + t) * 1024 * 1024,
                                           .order = i % 2 ? PixelOrder::BGRA : PixelOrder::RGBA});
                CHECK(image && image->format == reference->format && image->width == reference->width &&
                      image->height == reference->height);
                CHECK(image->pixels == (i % 2 ? bgra : reference->pixels));
            }

            // Hold all eight leases at once even if the scheduler serialized the decodes.
            detail::SandboxLease lease;
            CHECK(lease.get().run(1024 * 1024, [](auto*) {}));
            start.arrive_and_wait();
        });
    }
    for (auto& thread : workers)
        thread.join();
    check_pool_size();
    for (const auto& data : encoded)
        std::jthread([&] { CHECK(decode(data)); }).join();
    check_pool_size();
    check_reset();
    std::puts("8 concurrent workers, 800 trap cycles, pool limits and cross-thread reset passed");
}
