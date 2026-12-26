/*
 * Pure wasm32-none freestanding image decoder for Driscord (inspired by pg83/decode).
 *
 * Security invariants:
 * - Zero host imports (no WASI, no libc syscalls, no filesystem, no network, no clock).
 * - Runs strictly inside bounded Wasm linear memory (hard module cap: 64 MiB;
 *   plus per-instance soft cap via wasm_set_memory_limit).
 * - Pre-decode header validation rejects oversized dimensions/pixel counts
 *   before allocating any pixel buffer (stops decompression bombs).
 * - Format sniffing enforces required format (JPEG/PNG/GIF/BMP) before decoding.
 * - JPEG EXIF orientation parsing & pixel rotation run inside the sandbox.
 */

#include <stddef.h>
#include <stdint.h>

#define WASM_EXPORT(name) __attribute__((export_name(name)))
#define WASM_PAGE_SIZE 65536u
#define WASM_HARD_MAX_BYTES (64u * 1024u * 1024u)

/* --- Freestanding memory helpers (no libc imports; lowered to wasm bulk-memory) --- */

void* memcpy(void* dst, const void* src, size_t n) { return __builtin_memcpy(dst, src, n); }

void* memmove(void* dst, const void* src, size_t n) { return __builtin_memmove(dst, src, n); }

void* memset(void* dst, int c, size_t n) { return __builtin_memset(dst, c, n); }

int memcmp(const void* a, const void* b, size_t n) {
    const unsigned char* pa = (const unsigned char*) a;
    const unsigned char* pb = (const unsigned char*) b;
    for (size_t i = 0; i < n; ++i) {
        if (pa[i] != pb[i]) {
            return (int) pa[i] - (int) pb[i];
        }
    }
    return 0;
}

int abs(int x) { return x < 0 ? -x : x; }

/* --- Bounded linear-memory allocator --- */

extern unsigned char __heap_base;

typedef struct BlockHeader {
    uint32_t size; /* payload size in bytes, always 16-byte aligned */
    uint32_t is_free;
    struct BlockHeader* next;
    uint32_t _pad;
} BlockHeader;

_Static_assert(sizeof(BlockHeader) == 16, "BlockHeader must be 16 bytes");

static BlockHeader* g_free_head = NULL;
static uint32_t g_heap_cursor = 0;
static uint32_t g_soft_memory_limit = WASM_HARD_MAX_BYTES;

static uint32_t align16(uint32_t v) {
    if (v > UINT32_MAX - 15u) {
        return 0;
    }
    return (v + 15u) & ~15u;
}

static void heap_init_if_needed(void) {
    if (g_heap_cursor == 0) {
        uint32_t base = (uint32_t) (uintptr_t) &__heap_base;
        g_heap_cursor = align16(base);
    }
}

static int ensure_linear_memory(uint32_t target_end) {
    if (target_end > g_soft_memory_limit || target_end > WASM_HARD_MAX_BYTES) {
        return 0;
    }
    uint32_t cur_pages = (uint32_t) __builtin_wasm_memory_size(0);
    uint32_t cur_bytes = cur_pages * WASM_PAGE_SIZE;
    if (target_end <= cur_bytes) {
        return 1;
    }
    uint32_t needed_bytes = target_end - cur_bytes;
    uint32_t add_pages = (needed_bytes + WASM_PAGE_SIZE - 1u) / WASM_PAGE_SIZE;
    uint32_t new_total_pages = cur_pages + add_pages;
    if (new_total_pages < cur_pages || new_total_pages * WASM_PAGE_SIZE > g_soft_memory_limit ||
        new_total_pages * WASM_PAGE_SIZE > WASM_HARD_MAX_BYTES) {
        return 0;
    }
    if (__builtin_wasm_memory_grow(0, add_pages) == (size_t) -1) {
        return 0;
    }
    return 1;
}

static void* guest_malloc(size_t req) {
    if (req == 0) {
        req = 1;
    }
    if (req > g_soft_memory_limit) {
        return NULL;
    }
    uint32_t size = align16((uint32_t) req);
    if (size == 0) {
        return NULL;
    }

    heap_init_if_needed();

    /* First-fit search in free list (contains only freed blocks) */
    BlockHeader** prev = &g_free_head;
    for (BlockHeader* b = g_free_head; b != NULL; prev = &b->next, b = b->next) {
        if (b->size >= size) {
            /* Split if remainder is large enough for a header + 16 bytes */
            if (b->size >= size + (uint32_t) sizeof(BlockHeader) + 16u) {
                BlockHeader* split = (BlockHeader*) ((unsigned char*) (b + 1) + size);
                split->size = b->size - size - (uint32_t) sizeof(BlockHeader);
                split->is_free = 1;
                split->next = b->next;
                split->_pad = 0;
                b->size = size;
                *prev = split;
            } else {
                *prev = b->next;
            }
            b->is_free = 0;
            b->next = NULL;
            return (void*) (b + 1);
        }
    }

    /* Bump allocate from linear memory */
    uint32_t total = size + (uint32_t) sizeof(BlockHeader);
    if (total < size || g_heap_cursor > UINT32_MAX - total) {
        return NULL;
    }
    uint32_t next_cursor = g_heap_cursor + total;
    if (!ensure_linear_memory(next_cursor)) {
        return NULL;
    }

    BlockHeader* b = (BlockHeader*) (uintptr_t) g_heap_cursor;
    g_heap_cursor = next_cursor;
    b->size = size;
    b->is_free = 0;
    b->next = NULL;
    b->_pad = 0;
    return (void*) (b + 1);
}

static void guest_free(void* ptr) {
    if (!ptr) {
        return;
    }
    BlockHeader* b = ((BlockHeader*) ptr) - 1;
    if (b->is_free) {
        return;
    }
    b->is_free = 1;
    b->next = g_free_head;
    g_free_head = b;
}

static void* guest_realloc(void* ptr, size_t new_req) {
    if (!ptr) {
        return guest_malloc(new_req);
    }
    if (new_req == 0) {
        guest_free(ptr);
        return NULL;
    }
    BlockHeader* b = ((BlockHeader*) ptr) - 1;
    if (new_req <= b->size) {
        return ptr;
    }
    void* fresh = guest_malloc(new_req);
    if (!fresh) {
        return NULL;
    }
    memcpy(fresh, ptr, b->size);
    guest_free(ptr);
    return fresh;
}

/* --- stb_image configuration --- */

#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
#if !defined(__wasm_simd128__)
#define STBI_NO_SIMD
#endif
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 4096
#define STBI_MALLOC(sz) guest_malloc(sz)
#define STBI_REALLOC(p, newsz) guest_realloc(p, newsz)
#define STBI_FREE(p) guest_free(p)
#define STBI_ASSERT(x)                                                                                                 \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            __builtin_trap();                                                                                          \
        }                                                                                                              \
    } while (0)

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

/* --- Format sniffing --- */

enum ImageFormat
{
    FMT_ANY = 0,
    FMT_JPEG = 1,
    FMT_PNG = 2,
    FMT_GIF = 3,
    FMT_BMP = 4,
};

static uint32_t sniff_format(const uint8_t* data, uint32_t len) {
    if (len >= 2 && data[0] == 0xFF && data[1] == 0xD8) {
        return FMT_JPEG;
    }
    if (len >= 8 && data[0] == 0x89 && data[1] == 0x50 && data[2] == 0x4E && data[3] == 0x47 && data[4] == 0x0D &&
        data[5] == 0x0A && data[6] == 0x1A && data[7] == 0x0A) {
        return FMT_PNG;
    }
    if (len >= 6 && data[0] == 'G' && data[1] == 'I' && data[2] == 'F' && data[3] == '8' &&
        (data[4] == '7' || data[4] == '9') && data[5] == 'a') {
        return FMT_GIF;
    }
    if (len >= 2 && data[0] == 'B' && data[1] == 'M') {
        return FMT_BMP;
    }
    return FMT_ANY;
}

/* --- Sandboxed JPEG EXIF orientation parser (values 1..8, default 1) --- */

static uint16_t read_u16(const uint8_t* p, int le) {
    return le ? (uint16_t) ((uint16_t) p[0] | ((uint16_t) p[1] << 8))
              : (uint16_t) (((uint16_t) p[0] << 8) | (uint16_t) p[1]);
}

static uint32_t read_u32(const uint8_t* p, int le) {
    return le ? ((uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24))
              : (((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | (uint32_t) p[3]);
}

static uint32_t parse_jpeg_exif_orientation(const uint8_t* data, uint32_t len) {
    if (len < 4 || data[0] != 0xFF || data[1] != 0xD8) {
        return 1;
    }
    uint32_t pos = 2;
    while (pos + 4 <= len) {
        if (data[pos] != 0xFF) {
            break;
        }
        while (pos < len && data[pos] == 0xFF) {
            pos++;
        }
        if (pos >= len) {
            break;
        }
        uint8_t marker = data[pos++];
        if (marker == 0xD9 || marker == 0xDA) {
            break; /* EOI or SOS */
        }
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
            continue; /* standalone marker */
        }
        if (pos + 2 > len) {
            break;
        }
        uint32_t seg_len = read_u16(data + pos, 0);
        if (seg_len < 2 || pos + seg_len > len) {
            break;
        }
        if (marker == 0xE1 && seg_len >= 16) {
            const uint8_t* seg = data + pos + 2;
            uint32_t seg_payload = seg_len - 2;
            if (seg_payload >= 14 && memcmp(seg, "Exif\0\0", 6) == 0) {
                const uint8_t* tiff = seg + 6;
                uint32_t tiff_len = seg_payload - 6;
                int le = 0;
                if (tiff[0] == 'I' && tiff[1] == 'I') {
                    le = 1;
                } else if (tiff[0] == 'M' && tiff[1] == 'M') {
                    le = 0;
                } else {
                    return 1;
                }
                if (read_u16(tiff + 2, le) != 42u) {
                    return 1;
                }
                uint32_t ifd_off = read_u32(tiff + 4, le);
                if (ifd_off + 2 > tiff_len || ifd_off > tiff_len) {
                    return 1;
                }
                uint32_t entries = read_u16(tiff + ifd_off, le);
                uint32_t entry_pos = ifd_off + 2;
                for (uint32_t i = 0; i < entries && entry_pos + 12 <= tiff_len; ++i, entry_pos += 12) {
                    uint16_t tag = read_u16(tiff + entry_pos, le);
                    if (tag == 0x0112u) {
                        uint16_t type = read_u16(tiff + entry_pos + 2, le);
                        uint32_t count = read_u32(tiff + entry_pos + 4, le);
                        if (type == 3u && count == 1u) {
                            uint16_t val = read_u16(tiff + entry_pos + 8, le);
                            if (val >= 1u && val <= 8u) {
                                return val;
                            }
                        }
                        return 1;
                    }
                }
                return 1;
            }
        }
        pos += seg_len;
    }
    return 1;
}

static uint8_t* apply_orientation_rgba(const uint8_t* src,
                                       uint32_t w,
                                       uint32_t h,
                                       uint32_t orientation,
                                       uint32_t* out_w,
                                       uint32_t* out_h) {
    uint32_t dw = (orientation >= 5u) ? h : w;
    uint32_t dh = (orientation >= 5u) ? w : h;
    uint64_t total_bytes = (uint64_t) dw * (uint64_t) dh * 4u;
    if (total_bytes > UINT32_MAX) {
        return NULL;
    }
    uint8_t* dst = (uint8_t*) guest_malloc((size_t) total_bytes);
    if (!dst) {
        return NULL;
    }
    const uint32_t* s = (const uint32_t*) (const void*) src;
    uint32_t* d = (uint32_t*) (void*) dst;
    const uint32_t tile = 32u;

    switch (orientation) {
        case 2:
            for (uint32_t y = 0; y < h; ++y) {
                const uint32_t* sr = s + (size_t) y * w;
                uint32_t* dr = d + (size_t) y * w;
                for (uint32_t x = 0; x < w; ++x) {
                    dr[w - 1u - x] = sr[x];
                }
            }
            break;
        case 3: {
            size_t n = (size_t) w * (size_t) h;
            for (size_t i = 0; i < n; ++i) {
                d[n - 1u - i] = s[i];
            }
            break;
        }
        case 4:
            for (uint32_t y = 0; y < h; ++y) {
                memcpy(d + (size_t) (h - 1u - y) * w, s + (size_t) y * w, (size_t) w * 4u);
            }
            break;
        case 5:
            for (uint32_t ty = 0; ty < h; ty += tile) {
                uint32_t y_end = (ty + tile < h) ? (ty + tile) : h;
                for (uint32_t tx = 0; tx < w; tx += tile) {
                    uint32_t x_end = (tx + tile < w) ? (tx + tile) : w;
                    for (uint32_t y = ty; y < y_end; ++y) {
                        const uint32_t* sr = s + (size_t) y * w;
                        for (uint32_t x = tx; x < x_end; ++x) {
                            d[(size_t) x * dw + y] = sr[x];
                        }
                    }
                }
            }
            break;
        case 6:
            for (uint32_t ty = 0; ty < h; ty += tile) {
                uint32_t y_end = (ty + tile < h) ? (ty + tile) : h;
                for (uint32_t tx = 0; tx < w; tx += tile) {
                    uint32_t x_end = (tx + tile < w) ? (tx + tile) : w;
                    for (uint32_t y = ty; y < y_end; ++y) {
                        const uint32_t* sr = s + (size_t) y * w;
                        uint32_t dx = h - 1u - y;
                        for (uint32_t x = tx; x < x_end; ++x) {
                            d[(size_t) x * dw + dx] = sr[x];
                        }
                    }
                }
            }
            break;
        case 7:
            for (uint32_t ty = 0; ty < h; ty += tile) {
                uint32_t y_end = (ty + tile < h) ? (ty + tile) : h;
                for (uint32_t tx = 0; tx < w; tx += tile) {
                    uint32_t x_end = (tx + tile < w) ? (tx + tile) : w;
                    for (uint32_t y = ty; y < y_end; ++y) {
                        const uint32_t* sr = s + (size_t) y * w;
                        uint32_t dx = h - 1u - y;
                        for (uint32_t x = tx; x < x_end; ++x) {
                            d[(size_t) (w - 1u - x) * dw + dx] = sr[x];
                        }
                    }
                }
            }
            break;
        case 8:
            for (uint32_t ty = 0; ty < h; ty += tile) {
                uint32_t y_end = (ty + tile < h) ? (ty + tile) : h;
                for (uint32_t tx = 0; tx < w; tx += tile) {
                    uint32_t x_end = (tx + tile < w) ? (tx + tile) : w;
                    for (uint32_t y = ty; y < y_end; ++y) {
                        const uint32_t* sr = s + (size_t) y * w;
                        for (uint32_t x = tx; x < x_end; ++x) {
                            d[(size_t) (w - 1u - x) * dw + y] = sr[x];
                        }
                    }
                }
            }
            break;
        default:
            memcpy(dst, src, (size_t) total_bytes);
            break;
    }
    *out_w = dw;
    *out_h = dh;
    return dst;
}

/* --- Exported Wasm ABI (inspired by pg83/decode) --- */

typedef struct DecodedHeader {
    uint32_t width;
    uint32_t height;
    uint32_t format;
    uint32_t reserved;
    /* Followed immediately by width * height * 4 RGBA8888 bytes */
} DecodedHeader;

WASM_EXPORT("wasm_set_memory_limit")
void wasm_set_memory_limit(uint32_t limit_bytes) {
    if (limit_bytes < WASM_PAGE_SIZE * 16u) {
        limit_bytes = WASM_PAGE_SIZE * 16u;
    }
    if (limit_bytes > WASM_HARD_MAX_BYTES) {
        limit_bytes = WASM_HARD_MAX_BYTES;
    }
    g_soft_memory_limit = limit_bytes;
}

WASM_EXPORT("wasm_alloc")
uint32_t wasm_alloc(uint32_t size) {
    void* p = guest_malloc(size);
    return (uint32_t) (uintptr_t) p;
}

WASM_EXPORT("wasm_free")
void wasm_free(uint32_t ptr) { guest_free((void*) (uintptr_t) ptr); }

WASM_EXPORT("wasm_heap_base")
uint32_t wasm_heap_base(void) { return align16((uint32_t) (uintptr_t) &__heap_base); }

WASM_EXPORT("wasm_decode")
uint32_t wasm_decode(uint32_t data_ptr,
                     uint32_t data_len,
                     uint32_t max_w,
                     uint32_t max_h,
                     uint32_t max_pixels,
                     uint32_t required_format,
                     uint32_t apply_exif) {
    if (data_ptr == 0 || data_len == 0 || data_len > 0x7FFFFFFFu) {
        return 0;
    }
    const uint8_t* data = (const uint8_t*) (uintptr_t) data_ptr;
    uint32_t fmt = sniff_format(data, data_len);
    if (fmt == FMT_ANY) {
        return 0;
    }
    if (required_format != FMT_ANY && fmt != required_format) {
        return 0;
    }

    /* Pre-decode header probe: reject dimension/pixel bombs before allocating pixels. */
    int info_w = 0;
    int info_h = 0;
    int info_comp = 0;
    if (!stbi_info_from_memory(data, (int) data_len, &info_w, &info_h, &info_comp)) {
        return 0;
    }
    if (info_w <= 0 || info_h <= 0) {
        return 0;
    }

    uint32_t orientation = 1;
    if (apply_exif && fmt == FMT_JPEG) {
        orientation = parse_jpeg_exif_orientation(data, data_len);
    }

    uint32_t eff_w = (orientation >= 5u) ? (uint32_t) info_h : (uint32_t) info_w;
    uint32_t eff_h = (orientation >= 5u) ? (uint32_t) info_w : (uint32_t) info_h;
    if (max_w > 0 && (eff_w > max_w || (uint32_t) info_w > max_w)) {
        return 0;
    }
    if (max_h > 0 && (eff_h > max_h || (uint32_t) info_h > max_h)) {
        return 0;
    }
    uint64_t pixels = (uint64_t) (uint32_t) info_w * (uint64_t) (uint32_t) info_h;
    if (pixels == 0 || (max_pixels > 0 && pixels > (uint64_t) max_pixels)) {
        return 0;
    }
    uint64_t rgba_bytes = pixels * 4u;
    if (rgba_bytes > UINT32_MAX - sizeof(DecodedHeader) || rgba_bytes >= g_soft_memory_limit) {
        return 0;
    }

    /* Full decode into RGBA8888 inside Wasm linear memory. */
    int w = 0;
    int h = 0;
    int comp = 0;
    stbi_uc* decoded = stbi_load_from_memory(data, (int) data_len, &w, &h, &comp, 4);
    if (!decoded) {
        return 0;
    }
    if (w <= 0 || h <= 0 || (uint32_t) w != (uint32_t) info_w || (uint32_t) h != (uint32_t) info_h) {
        stbi_image_free(decoded);
        return 0;
    }

    uint32_t final_w = (uint32_t) w;
    uint32_t final_h = (uint32_t) h;
    uint8_t* final_pixels = decoded;

    if (orientation > 1u && orientation <= 8u) {
        uint8_t* rotated = apply_orientation_rgba(decoded, (uint32_t) w, (uint32_t) h, orientation, &final_w, &final_h);
        stbi_image_free(decoded);
        if (!rotated) {
            return 0;
        }
        final_pixels = rotated;
    }

    uint64_t out_rgba_bytes = (uint64_t) final_w * (uint64_t) final_h * 4u;
    if (out_rgba_bytes > UINT32_MAX - sizeof(DecodedHeader) || (uintptr_t) final_pixels < sizeof(DecodedHeader)) {
        guest_free(final_pixels);
        return 0;
    }

    /* Reuse the 16-byte BlockHeader immediately preceding final_pixels as DecodedHeader (zero-copy). */
    _Static_assert(sizeof(DecodedHeader) == sizeof(BlockHeader), "DecodedHeader must match BlockHeader size");
    DecodedHeader* out = ((DecodedHeader*) (void*) final_pixels) - 1;
    out->width = final_w;
    out->height = final_h;
    out->format = fmt;
    out->reserved = 0;
    return (uint32_t) (uintptr_t) out;
}

/* Deterministic trap self-test entry point used by unit tests to verify host trap isolation. */
WASM_EXPORT("wasm_selftest_trap")
uint32_t wasm_selftest_trap(uint32_t kind) {
    if (kind == 1u) {
        __builtin_trap(); /* WASM_RT_TRAP_UNREACHABLE */
    }
    if (kind == 2u) {
        volatile uint32_t* oob = (volatile uint32_t*) (uintptr_t) 0x7FFFFFF0u;
        return *oob; /* WASM_RT_TRAP_OOB */
    }
    if (kind == 3u) {
        volatile uint32_t zero = 0u;
        return 42u / zero; /* WASM_RT_TRAP_DIV_BY_ZERO */
    }
    return 0u;
}
