#include "traps.hpp"
#include <barrier>
#include <thread>
#include <algorithm>

using namespace fixtures;

int main() {
    std::array<Bytes,4> encoded;
    for (size_t i=0;i<encoded.size();++i)
        encoded[i]=load(samples[i].name);

    std::barrier start(4);
    std::array<std::jthread,4> workers;
    for (size_t t=0;t<workers.size();++t) {
        workers[t]=std::jthread([&,t] {
            start.arrive_and_wait();
            const auto& data = encoded[t];
            auto reference = decode(data);
            CHECK(reference && reference->format==samples[t].format);
            CHECK(reference->width==samples[t].width && reference->height==samples[t].height);
            auto bgra=reference->pixels;
            for(size_t i=0;i<bgra.size();i+=4)
                std::swap(bgra[i],bgra[i+2]);
            for (unsigned i=0;i<100;++i) {
                check_trap(1+(t+i)%3);
                CHECK(!decode(data,{.max_pixels=1}));
                auto image = decode(data,{.max_memory_bytes=uint32_t(1+t)*1024*1024,
                                          .order=i%2 ? PixelOrder::BGRA : PixelOrder::RGBA});
                CHECK(image && image->format==reference->format && image->width==reference->width &&
                      image->height==reference->height);
                CHECK(image->pixels==(i%2 ? bgra : reference->pixels));
            }
        });
    }
    for(auto& thread : workers)
        thread.join();
    std::puts("4 concurrent cold starts, 400 isolated trap, rejection and decode cycles passed");
}
