#include "fixtures.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <vector>

namespace {
double cpu_time_us() {
#if defined(CLOCK_PROCESS_CPUTIME_ID)
    timespec ts{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) == 0) {
        return static_cast<double>(ts.tv_sec) * 1e6 + static_cast<double>(ts.tv_nsec) * 1e-3;
    }
#endif
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double, std::micro>(clock::now().time_since_epoch()).count();
}

double median3(std::array<double, 3> values) {
    std::sort(values.begin(), values.end());
    return values[1];
}

volatile std::uint64_t g_sink = 0;
} // namespace

int main() {
    using namespace fixtures;
    constexpr int kWarmup = 50;
    constexpr int kIters = 1000;

    std::printf("wasm-image-decoder micro-benchmark (%d warmup + %d iters, 3-round median, CLOCK_PROCESS_CPUTIME_ID)\n",
                kWarmup, kIters);
    std::printf("%-18s %10s %10s %12s\n", "fixture", "us/decode", "decodes/s", "bytes");

    auto measure = [&](const Sample& sample, const Bytes& encoded) {
        DecodeLimits limits{};
        limits.required_format = sample.format;
        limits.apply_exif_orientation = (sample.format == ImageFormat::Jpeg);

        for (int i = 0; i < kWarmup; ++i) {
            auto image = decode(encoded, limits);
            CHECK(image && image->width == sample.width && image->height == sample.height);
            g_sink += image->pixels[0];
        }

        std::array<double, 3> rounds{};
        for (int r = 0; r < 3; ++r) {
            const double t0 = cpu_time_us();
            std::uint64_t acc = 0;
            for (int i = 0; i < kIters; ++i) {
                auto image = decode(encoded, limits);
                CHECK(image);
                acc += image->pixels[0] + image->pixels.back();
            }
            const double t1 = cpu_time_us();
            g_sink += acc;
            rounds[r] = (t1 - t0) / static_cast<double>(kIters);
        }

        const double med_us = median3(rounds);
        const double rate = med_us > 0.0 ? 1e6 / med_us : 0.0;
        std::printf("%-18s %10.2f %10.0f %12zu\n", sample.name, med_us, rate, encoded.size());
    };
    for (const auto& sample : samples)
        measure(sample, load(sample.name));

    const auto avatar = square_bmp(32);
    measure({"32x32", ImageFormat::Bmp, 32, 32}, avatar);
    CHECK(decode(square_bmp(640)));
    measure({"32x32 after 640", ImageFormat::Bmp, 32, 32}, avatar);
    CHECK(decode(square_bmp(1024)));
    measure({"32x32 after 1024", ImageFormat::Bmp, 32, 32}, avatar);
    return 0;
}
