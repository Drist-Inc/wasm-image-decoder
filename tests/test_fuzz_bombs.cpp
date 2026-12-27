#include "traps.hpp"
#include <algorithm>
#include <random>
#include <ranges>

using namespace fixtures;
constexpr uint32_t mib = 1024*1024;

void bombs() {
    auto png = load("rgba.png");
    for (int offset : {16,20}) {
        png[offset+2]=png[offset+3]=255;
    }
    CHECK(!decode(png));
    auto jpeg = load("baseline.jpg");
    constexpr uint8_t sof[] = {0xff,0xc0};
    auto frame = std::ranges::search(jpeg,sof);
    CHECK(jpeg.end()-frame.begin() >= 9);
    std::fill_n(frame.begin()+5,4,255);
    CHECK(!decode(jpeg));
    auto gif = load("static.gif");
    std::fill_n(gif.begin()+6,4,255);
    CHECK(!decode(gif));
    auto bmp = load("bottom24.bmp");
    for (int offset : {18,22})
        bmp[offset]=bmp[offset+1]=255;
    CHECK(!decode(bmp));
    auto corrupt = load("rgba.png");
    CHECK(corrupt[37]=='I' && corrupt[40]=='T');
    corrupt[41] ^= 0xff;
    CHECK(!decode(corrupt));
}

void limits() {
    auto data = load("rgba.png");
    CHECK(decode({})==std::unexpected(DecodeError::EmptyInput));
    CHECK(decode(data,{.max_input_bytes=data.size()-1})==std::unexpected(DecodeError::InputTooLarge));
    CHECK(!decode(data,{.max_width=2}));
    CHECK(!decode(data,{.max_height=1}));
    CHECK(!decode(data,{.max_pixels=5}));
    CHECK(!decode(data,{.max_width=0}));
    CHECK(!decode(data,{.max_pixels=0}));
    CHECK(decode(data,{.max_input_bytes=data.size(),.max_width=3,.max_height=2,.max_pixels=6,.max_memory_bytes=mib}));
    CHECK(decode(data,{.max_memory_bytes=mib-1})==std::unexpected(DecodeError::MemoryLimitExceeded));
    data.resize(900*1024);
    CHECK(decode(data,{.max_memory_bytes=mib})==std::unexpected(DecodeError::MemoryLimitExceeded));
    CHECK(decode(data,{.max_memory_bytes=2*mib}));
    auto large = load("large.png");
    CHECK(!decode(large,{.max_memory_bytes=2*mib}));
    CHECK(decode(large,{.max_memory_bytes=8*mib}));
    // Tightening max_memory_bytes after a larger decode must still enforce the smaller cap.
    CHECK(!decode(large,{.max_memory_bytes=2*mib}));
    CHECK(decode(data,{.max_memory_bytes=mib})==std::unexpected(DecodeError::MemoryLimitExceeded));
    CHECK(decode(load("rgba.png"),{.max_memory_bytes=mib}));

    // Exercise the guest allocator independently of the wrapper's extra page limit.
    detail::Sandbox sandbox;
    CHECK(sandbox.run([](auto* instance) {
        w2c_driscord__img__decoder_wasm_set_memory_limit(instance,mib);
        CHECK(!w2c_driscord__img__decoder_wasm_alloc(instance,mib));
        CHECK(instance->w2c_memory.size == 5 * WASM_DEFAULT_PAGE_SIZE);
        w2c_driscord__img__decoder_wasm_set_memory_limit(instance,2*mib);
        CHECK(w2c_driscord__img__decoder_wasm_alloc(instance,mib));
        CHECK(instance->w2c_memory.size>mib && instance->w2c_memory.size<=2*mib);
    }));
}

void exercise(std::span<const uint8_t> data, ImageFormat format) {
    // stb accepts some partial streams. Any returned image still has to satisfy every cap.
    auto image = decode(data,{.max_width=128,.max_height=128,.max_pixels=8192,.max_memory_bytes=2*mib,
                              .required_format=format,.apply_exif_orientation=true});
    if (image) {
        CHECK(data.size()>=10 && image->format==format);
        CHECK(image->width>0 && image->width<=128 && image->height>0 && image->height<=128);
        CHECK(image->width*image->height<=8192);
        CHECK(image->pixels.size()==4*image->width*image->height);
    }
}

int main() {
    bombs();
    limits();
    std::mt19937 rng(0xd815c08d);
    size_t prefixes=0, mutations=0;
    for (const auto& sample : samples) {
        auto data = load(sample.name);
        CHECK(decode(data));
        for (size_t i=0;i<data.size();++i) {
            exercise(std::span(data).first(i),sample.format);
            ++prefixes;
        }
        for (int i=0;i<200;++i) {
            auto changed = data;
            for (unsigned flips=1+rng()%4; flips; --flips)
                changed[rng()%changed.size()] ^= uint8_t(1u << (rng()%8));
            if (changed==data)
                changed.back() ^= 1;
            exercise(changed,sample.format);
            ++mutations;
        }
    }
    CHECK(mutations>=2000);
    const auto valid = load("rgba.png");
    for (int i=0;i<200;++i) {
        check_trap(1+i%3);
        auto recovered = decode(valid);
        CHECK(recovered && recovered->pixels.size()==24 && recovered->pixels[0]==240);
    }
    std::printf("4 dimension bombs, memory limits, %zu prefixes, %zu mutations and 200 trap recoveries passed\n",
                prefixes,mutations);
}
