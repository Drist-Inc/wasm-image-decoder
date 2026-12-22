#include "fixtures.hpp"
#include <algorithm>
#include <sys/mman.h>
#include <unistd.h>

using namespace fixtures;

class GuardedPage {
    const size_t size = sysconf(_SC_PAGESIZE);
    uint8_t* base = static_cast<uint8_t*>(mmap(nullptr,3*size,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
    uint8_t* data = base + size;
  public:
    GuardedPage() { CHECK(base != MAP_FAILED); }
    ~GuardedPage() { CHECK(munmap(base,3*size)==0); }
    void protect(int flags) { CHECK(mprotect(data,size,flags)==0); }
    std::span<uint8_t> place(size_t count, int offset) {
        protect(PROT_READ|PROT_WRITE);
        CHECK(count + 16 <= size);
        std::fill_n(data,size,0xa5);
        return {data + (offset < 0 ? size-count : size_t(offset)), count};
    }
    void verify(std::span<uint8_t> output, size_t written) {
        auto intact = [](uint8_t b){return b==0xa5;};
        CHECK(std::all_of(data,output.data(),intact));
        CHECK(std::all_of(output.data()+written,data+size,intact));
    }
};

int main() {
    GuardedPage in, out;
    int cases = 0;
    for (const auto& sample : samples) {
        const auto encoded = load(sample.name);
        for (auto order : {PixelOrder::RGBA,PixelOrder::BGRA}) {
            DecodeLimits limits{.order=order};
            for (size_t length : {encoded.size(),encoded.size()-1,encoded.size()/2,size_t(4)}) {
                auto reference = decode(std::span(encoded).first(length),limits);
                if (length==encoded.size())
                    CHECK(reference);
                if (length==4)
                    CHECK(!reference);
                const size_t bytes = sample.width*sample.height*4;
                for (int offset : {-1,0,1,3,7,15}) {
                    auto input = in.place(length,offset);
                    std::copy_n(encoded.begin(),length,input.begin());
                    in.protect(PROT_READ);
                    for (int dest : {-1,0,1,5,13}) {
                        for (size_t capacity : {bytes,bytes-1}) {
                            auto output = out.place(capacity,dest);
                            auto result = decode_into(input,output,limits);
                            if (!reference) {
                                CHECK(result==std::unexpected(reference.error()));
                            } else if (capacity < reference->pixels.size()) {
                                CHECK(result==std::unexpected(DecodeError::OutputTooSmall));
                            } else {
                                CHECK(result && result->width==sample.width && result->height==sample.height);
                                CHECK(result->format==sample.format);
                                CHECK(std::ranges::equal(output,reference->pixels));
                            }
                            out.verify(output,result ? bytes : 0);
                            ++cases;
                        }
                    }
                }
            }
        }
    }
    std::printf("%d protected input and output cases passed\n",cases);
}
