/*
 * Self-contained, zero-dependency WebAssembly SIMD128 runtime shim for wasm2c.
 *
 * Implements the simde_wasm_* subset emitted by WABT wasm2c with:
 * - x86_64 / x86 SSE2 baseline (<emmintrin.h>, zero SSE3/SSSE3/SSE4.1/AVX leaks)
 * - ARM64 NEON (<arm_neon.h>)
 * - Portable C11 scalar fallback for all other targets
 */

#ifndef WASM_RT_SIMDE_WASM_SIMD128_H_
#define WASM_RT_SIMDE_WASM_SIMD128_H_

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define W2C_SIMD_SSE2 1
#include <emmintrin.h>
#if defined(__SSSE3__)
#include <tmmintrin.h>
#endif
#if defined(__SSE4_1__)
#include <smmintrin.h>
#endif
typedef __m128i simde_v128_t;
#elif defined(__aarch64__) || defined(_M_ARM64)
#define W2C_SIMD_NEON 1
#include <arm_neon.h>
typedef uint8x16_t simde_v128_t;
#else
#define W2C_SIMD_SCALAR 1
typedef struct {
  uint8_t u8[16];
} simde_v128_t;
#endif

#if defined(__GNUC__) || defined(__clang__)
typedef int8_t w2c_v16i8_t __attribute__((vector_size(16)));
typedef uint8_t w2c_v16u8_t __attribute__((vector_size(16)));
#define W2C_SIMD_INLINE static inline __attribute__((always_inline))
#elif defined(_MSC_VER)
#define W2C_SIMD_INLINE static __forceinline
#else
#define W2C_SIMD_INLINE static inline
#endif

typedef union {
  simde_v128_t v;
  int8_t i8[16];
  uint8_t u8[16];
  int16_t i16[8];
  uint16_t u16[8];
  int32_t i32[4];
  uint32_t u32[4];
  int64_t i64[2];
  uint64_t u64[2];
  float f32[4];
  double f64[2];
} w2c_v128_u;

W2C_SIMD_INLINE w2c_v128_u w2c_to_u(simde_v128_t v) {
  w2c_v128_u u;
  u.v = v;
  return u;
}

W2C_SIMD_INLINE simde_v128_t w2c_from_u(w2c_v128_u u) {
  return u.v;
}

/* --- Load / Store --- */

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_load(const void* mem) {
#if defined(W2C_SIMD_SSE2)
  return _mm_loadu_si128((const __m128i*)mem);
#elif defined(W2C_SIMD_NEON)
  return vld1q_u8((const uint8_t*)mem);
#else
  simde_v128_t r;
  memcpy(&r, mem, 16);
  return r;
#endif
}

W2C_SIMD_INLINE void simde_wasm_v128_store(void* mem, simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  _mm_storeu_si128((__m128i*)mem, a);
#elif defined(W2C_SIMD_NEON)
  vst1q_u8((uint8_t*)mem, a);
#else
  memcpy(mem, &a, 16);
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_load32_zero(const void* mem) {
  uint32_t x;
  memcpy(&x, mem, 4);
#if defined(W2C_SIMD_SSE2)
  return _mm_cvtsi32_si128((int)x);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vsetq_lane_u32(x, vdupq_n_u32(0), 0));
#else
  w2c_v128_u u;
  memset(&u, 0, sizeof(u));
  u.u32[0] = x;
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_load64_zero(const void* mem) {
  uint64_t x;
  memcpy(&x, mem, 8);
#if defined(W2C_SIMD_SSE2)
  return _mm_loadl_epi64((const __m128i*)&x);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u64(vsetq_lane_u64(x, vdupq_n_u64(0), 0));
#else
  w2c_v128_u u;
  memset(&u, 0, sizeof(u));
  u.u64[0] = x;
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_load8_splat(const void* mem) {
  uint8_t x;
  memcpy(&x, mem, 1);
#if defined(W2C_SIMD_SSE2)
  return _mm_set1_epi8((char)x);
#elif defined(W2C_SIMD_NEON)
  return vdupq_n_u8(x);
#else
  w2c_v128_u u;
  memset(u.u8, x, 16);
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_load16_splat(const void* mem) {
  uint16_t x;
  memcpy(&x, mem, 2);
#if defined(W2C_SIMD_SSE2)
  return _mm_set1_epi16((short)x);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u16(vdupq_n_u16(x));
#else
  w2c_v128_u u;
  for (int i = 0; i < 8; ++i) u.u16[i] = x;
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_load32_splat(const void* mem) {
  uint32_t x;
  memcpy(&x, mem, 4);
#if defined(W2C_SIMD_SSE2)
  return _mm_set1_epi32((int)x);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vdupq_n_u32(x));
#else
  w2c_v128_u u;
  for (int i = 0; i < 4; ++i) u.u32[i] = x;
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_load64_splat(const void* mem) {
  uint64_t x;
  memcpy(&x, mem, 8);
#if defined(W2C_SIMD_SSE2)
  return _mm_set1_epi64x((long long)x);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u64(vdupq_n_u64(x));
#else
  w2c_v128_u u;
  u.u64[0] = x;
  u.u64[1] = x;
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_load8x8(const void* mem) {
#if defined(W2C_SIMD_SSE2)
  __m128i v = _mm_loadl_epi64((const __m128i*)mem);
#if defined(__SSE4_1__)
  return _mm_cvtepi8_epi16(v);
#else
  return _mm_srai_epi16(_mm_unpacklo_epi8(v, v), 8);
#endif
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s16(vmovl_s8(vld1_s8((const int8_t*)mem)));
#else
  w2c_v128_u u;
  const int8_t* p = (const int8_t*)mem;
  for (int i = 0; i < 8; ++i) u.i16[i] = (int16_t)p[i];
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u16x8_load8x8(const void* mem) {
#if defined(W2C_SIMD_SSE2)
  __m128i v = _mm_loadl_epi64((const __m128i*)mem);
  return _mm_unpacklo_epi8(v, _mm_setzero_si128());
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u16(vmovl_u8(vld1_u8((const uint8_t*)mem)));
#else
  w2c_v128_u u;
  const uint8_t* p = (const uint8_t*)mem;
  for (int i = 0; i < 8; ++i) u.u16[i] = (uint16_t)p[i];
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_load16x4(const void* mem) {
#if defined(W2C_SIMD_SSE2)
  __m128i v = _mm_loadl_epi64((const __m128i*)mem);
#if defined(__SSE4_1__)
  return _mm_cvtepi16_epi32(v);
#else
  return _mm_srai_epi32(_mm_unpacklo_epi16(v, v), 16);
#endif
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s32(vmovl_s16(vld1_s16((const int16_t*)mem)));
#else
  w2c_v128_u u;
  int16_t tmp[4];
  memcpy(tmp, mem, 8);
  for (int i = 0; i < 4; ++i) u.i32[i] = (int32_t)tmp[i];
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u32x4_load16x4(const void* mem) {
#if defined(W2C_SIMD_SSE2)
  __m128i v = _mm_loadl_epi64((const __m128i*)mem);
  return _mm_unpacklo_epi16(v, _mm_setzero_si128());
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vmovl_u16(vld1_u16((const uint16_t*)mem)));
#else
  w2c_v128_u u;
  uint16_t tmp[4];
  memcpy(tmp, mem, 8);
  for (int i = 0; i < 4; ++i) u.u32[i] = (uint32_t)tmp[i];
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i64x2_load32x2(const void* mem) {
  int32_t tmp[2];
  memcpy(tmp, mem, 8);
#if defined(W2C_SIMD_SSE2)
  return _mm_set_epi64x((long long)tmp[1], (long long)tmp[0]);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s64(vmovl_s32(vld1_s32(tmp)));
#else
  w2c_v128_u u;
  u.i64[0] = tmp[0];
  u.i64[1] = tmp[1];
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u64x2_load32x2(const void* mem) {
  uint32_t tmp[2];
  memcpy(tmp, mem, 8);
#if defined(W2C_SIMD_SSE2)
  return _mm_set_epi64x((long long)(uint64_t)tmp[1], (long long)(uint64_t)tmp[0]);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u64(vmovl_u32(vld1_u32(tmp)));
#else
  w2c_v128_u u;
  u.u64[0] = tmp[0];
  u.u64[1] = tmp[1];
  return u.v;
#endif
}

#define simde_wasm_v128_load8_lane(mem, vec, lane) w2c_v128_load8_lane((mem), (vec), (lane))
W2C_SIMD_INLINE simde_v128_t w2c_v128_load8_lane(const void* mem, simde_v128_t vec, int lane) {
  w2c_v128_u u = w2c_to_u(vec);
  memcpy(&u.u8[lane], mem, 1);
  return u.v;
}

#define simde_wasm_v128_load16_lane(mem, vec, lane) w2c_v128_load16_lane((mem), (vec), (lane))
W2C_SIMD_INLINE simde_v128_t w2c_v128_load16_lane(const void* mem, simde_v128_t vec, int lane) {
  w2c_v128_u u = w2c_to_u(vec);
  memcpy(&u.u16[lane], mem, 2);
  return u.v;
}

#define simde_wasm_v128_load32_lane(mem, vec, lane) w2c_v128_load32_lane((mem), (vec), (lane))
W2C_SIMD_INLINE simde_v128_t w2c_v128_load32_lane(const void* mem, simde_v128_t vec, int lane) {
  w2c_v128_u u = w2c_to_u(vec);
  memcpy(&u.u32[lane], mem, 4);
  return u.v;
}

#define simde_wasm_v128_load64_lane(mem, vec, lane) w2c_v128_load64_lane((mem), (vec), (lane))
W2C_SIMD_INLINE simde_v128_t w2c_v128_load64_lane(const void* mem, simde_v128_t vec, int lane) {
  w2c_v128_u u = w2c_to_u(vec);
  memcpy(&u.u64[lane], mem, 8);
  return u.v;
}

#define simde_wasm_v128_store8_lane(mem, vec, lane) w2c_v128_store8_lane((mem), (vec), (lane))
W2C_SIMD_INLINE void w2c_v128_store8_lane(void* mem, simde_v128_t vec, int lane) {
  w2c_v128_u u = w2c_to_u(vec);
  memcpy(mem, &u.u8[lane], 1);
}

#define simde_wasm_v128_store16_lane(mem, vec, lane) w2c_v128_store16_lane((mem), (vec), (lane))
W2C_SIMD_INLINE void w2c_v128_store16_lane(void* mem, simde_v128_t vec, int lane) {
  w2c_v128_u u = w2c_to_u(vec);
  memcpy(mem, &u.u16[lane], 2);
}

#define simde_wasm_v128_store32_lane(mem, vec, lane) w2c_v128_store32_lane((mem), (vec), (lane))
W2C_SIMD_INLINE void w2c_v128_store32_lane(void* mem, simde_v128_t vec, int lane) {
#if defined(W2C_SIMD_SSE2)
  int32_t x;
  if (lane == 0) {
    x = _mm_cvtsi128_si32(vec);
  } else {
    w2c_v128_u u = w2c_to_u(vec);
    x = u.i32[lane];
  }
  memcpy(mem, &x, 4);
#else
  w2c_v128_u u = w2c_to_u(vec);
  memcpy(mem, &u.u32[lane], 4);
#endif
}

#define simde_wasm_v128_store64_lane(mem, vec, lane) w2c_v128_store64_lane((mem), (vec), (lane))
W2C_SIMD_INLINE void w2c_v128_store64_lane(void* mem, simde_v128_t vec, int lane) {
#if defined(W2C_SIMD_SSE2)
  if (lane == 0) {
    _mm_storel_epi64((__m128i*)mem, vec);
  } else {
    _mm_storel_epi64((__m128i*)mem, _mm_unpackhi_epi64(vec, vec));
  }
#elif defined(W2C_SIMD_NEON)
  uint64_t x = (lane == 0) ? vgetq_lane_u64(vreinterpretq_u64_u8(vec), 0)
                           : vgetq_lane_u64(vreinterpretq_u64_u8(vec), 1);
  memcpy(mem, &x, 8);
#else
  w2c_v128_u u = w2c_to_u(vec);
  memcpy(mem, &u.u64[lane], 8);
#endif
}

/* --- Constants & Splats --- */

W2C_SIMD_INLINE simde_v128_t simde_wasm_i64x2_make(int64_t a, int64_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_set_epi64x((long long)b, (long long)a);
#elif defined(W2C_SIMD_NEON)
  int64_t tmp[2] = {a, b};
  return vreinterpretq_u8_s64(vld1q_s64(tmp));
#else
  w2c_v128_u u;
  u.i64[0] = a;
  u.i64[1] = b;
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i8x16_const(
    int8_t c0, int8_t c1, int8_t c2, int8_t c3,
    int8_t c4, int8_t c5, int8_t c6, int8_t c7,
    int8_t c8, int8_t c9, int8_t c10, int8_t c11,
    int8_t c12, int8_t c13, int8_t c14, int8_t c15) {
#if defined(W2C_SIMD_SSE2)
  return _mm_setr_epi8(c0, c1, c2, c3, c4, c5, c6, c7, c8, c9, c10, c11, c12, c13, c14, c15);
#else
  w2c_v128_u u;
  u.i8[0] = c0;  u.i8[1] = c1;  u.i8[2] = c2;  u.i8[3] = c3;
  u.i8[4] = c4;  u.i8[5] = c5;  u.i8[6] = c6;  u.i8[7] = c7;
  u.i8[8] = c8;  u.i8[9] = c9;  u.i8[10] = c10; u.i8[11] = c11;
  u.i8[12] = c12; u.i8[13] = c13; u.i8[14] = c14; u.i8[15] = c15;
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i8x16_splat(int8_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_set1_epi8((char)a);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s8(vdupq_n_s8(a));
#else
  w2c_v128_u u;
  memset(u.i8, (unsigned char)a, 16);
  return u.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_splat(int32_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_set1_epi32((int)a);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s32(vdupq_n_s32(a));
#else
  w2c_v128_u u;
  for (int i = 0; i < 4; ++i) u.i32[i] = a;
  return u.v;
#endif
}

/* --- Lane Extract / Replace --- */

#define simde_wasm_i8x16_extract_lane(a, lane) (w2c_to_u(a).i8[(lane)])
#define simde_wasm_u8x16_extract_lane(a, lane) (w2c_to_u(a).u8[(lane)])
#define simde_wasm_i16x8_extract_lane(a, lane) (w2c_to_u(a).i16[(lane)])
#define simde_wasm_u16x8_extract_lane(a, lane) (w2c_to_u(a).u16[(lane)])
#define simde_wasm_i32x4_extract_lane(a, lane) (w2c_to_u(a).i32[(lane)])
#define simde_wasm_i64x2_extract_lane(a, lane) (w2c_to_u(a).i64[(lane)])
#define simde_wasm_f32x4_extract_lane(a, lane) (w2c_to_u(a).f32[(lane)])
#define simde_wasm_f64x2_extract_lane(a, lane) (w2c_to_u(a).f64[(lane)])

#define simde_wasm_i8x16_replace_lane(a, lane, v) w2c_i8x16_replace_lane((a), (lane), (v))
W2C_SIMD_INLINE simde_v128_t w2c_i8x16_replace_lane(simde_v128_t a, int lane, int8_t v) {
  w2c_v128_u u = w2c_to_u(a); u.i8[lane] = v; return u.v;
}

#define simde_wasm_u8x16_replace_lane(a, lane, v) w2c_u8x16_replace_lane((a), (lane), (v))
W2C_SIMD_INLINE simde_v128_t w2c_u8x16_replace_lane(simde_v128_t a, int lane, uint8_t v) {
  w2c_v128_u u = w2c_to_u(a); u.u8[lane] = v; return u.v;
}

#define simde_wasm_i16x8_replace_lane(a, lane, v) w2c_i16x8_replace_lane((a), (lane), (v))
W2C_SIMD_INLINE simde_v128_t w2c_i16x8_replace_lane(simde_v128_t a, int lane, int16_t v) {
#if defined(W2C_SIMD_SSE2)
  switch (lane) {
    case 0: return _mm_insert_epi16(a, v, 0);
    case 1: return _mm_insert_epi16(a, v, 1);
    case 2: return _mm_insert_epi16(a, v, 2);
    case 3: return _mm_insert_epi16(a, v, 3);
    case 4: return _mm_insert_epi16(a, v, 4);
    case 5: return _mm_insert_epi16(a, v, 5);
    case 6: return _mm_insert_epi16(a, v, 6);
    case 7: return _mm_insert_epi16(a, v, 7);
    default: return a;
  }
#else
  w2c_v128_u u = w2c_to_u(a); u.i16[lane] = v; return u.v;
#endif
}

#define simde_wasm_u16x8_replace_lane(a, lane, v) w2c_i16x8_replace_lane((a), (lane), (int16_t)(v))

#define simde_wasm_i32x4_replace_lane(a, lane, v) w2c_i32x4_replace_lane((a), (lane), (v))
W2C_SIMD_INLINE simde_v128_t w2c_i32x4_replace_lane(simde_v128_t a, int lane, int32_t v) {
  w2c_v128_u u = w2c_to_u(a); u.i32[lane] = v; return u.v;
}

#define simde_wasm_i64x2_replace_lane(a, lane, v) w2c_i64x2_replace_lane((a), (lane), (v))
W2C_SIMD_INLINE simde_v128_t w2c_i64x2_replace_lane(simde_v128_t a, int lane, int64_t v) {
  w2c_v128_u u = w2c_to_u(a); u.i64[lane] = v; return u.v;
}

#define simde_wasm_f32x4_replace_lane(a, lane, v) w2c_f32x4_replace_lane((a), (lane), (v))
W2C_SIMD_INLINE simde_v128_t w2c_f32x4_replace_lane(simde_v128_t a, int lane, float v) {
  w2c_v128_u u = w2c_to_u(a); u.f32[lane] = v; return u.v;
}

#define simde_wasm_f64x2_replace_lane(a, lane, v) w2c_f64x2_replace_lane((a), (lane), (v))
W2C_SIMD_INLINE simde_v128_t w2c_f64x2_replace_lane(simde_v128_t a, int lane, double v) {
  w2c_v128_u u = w2c_to_u(a); u.f64[lane] = v; return u.v;
}

/* --- Shuffle & Swizzle --- */

#if defined(__clang__)
#define simde_wasm_i8x16_shuffle(a, b, l0,l1,l2,l3,l4,l5,l6,l7,l8,l9,l10,l11,l12,l13,l14,l15) \
  ((simde_v128_t)__builtin_shufflevector( \
      (w2c_v16i8_t)(a), (w2c_v16i8_t)(b), \
      l0,l1,l2,l3,l4,l5,l6,l7,l8,l9,l10,l11,l12,l13,l14,l15))
#elif defined(__GNUC__)
#if defined(W2C_SIMD_SSE2) && !defined(__SSSE3__)
W2C_SIMD_INLINE simde_v128_t w2c_sse2_shuffle_i8x16(
    simde_v128_t a, simde_v128_t b,
    int l0, int l1, int l2, int l3, int l4, int l5, int l6, int l7,
    int l8, int l9, int l10, int l11, int l12, int l13, int l14, int l15) {
  if (l0 == 0 && l1 == 2 && l2 == 4 && l3 == 6 && l4 == 8 && l5 == 10 && l6 == 12 && l7 == 14 &&
      l8 == 0 && l9 == 0 && l10 == 0 && l11 == 0 && l12 == 0 && l13 == 0 && l14 == 0 && l15 == 0) {
    __m128i lo = _mm_packus_epi16(_mm_and_si128(a, _mm_set1_epi16(0x00FF)), _mm_setzero_si128());
    __m128i hi = _mm_shufflelo_epi16(_mm_unpacklo_epi8(lo, lo), 0);
    return _mm_unpacklo_epi64(lo, hi);
  }
  if (l0 == 0 && l1 == 1 && l2 == 2 && l3 == 16 &&
      l4 == 3 && l5 == 4 && l6 == 5 && l7 == 16 &&
      l8 == 6 && l9 == 7 && l10 == 8 && l11 == 16 &&
      l12 == 9 && l13 == 10 && l14 == 11 && l15 == 16) {
    __m128i p0 = a;
    __m128i p1 = _mm_srli_si128(a, 3);
    __m128i p2 = _mm_srli_si128(a, 6);
    __m128i p3 = _mm_srli_si128(a, 9);
    __m128i rgb = _mm_and_si128(
        _mm_unpacklo_epi64(_mm_unpacklo_epi32(p0, p1), _mm_unpacklo_epi32(p2, p3)),
        _mm_set1_epi32(0x00FFFFFF));
    __m128i alpha = _mm_slli_epi32(_mm_set1_epi32(_mm_cvtsi128_si32(b) & 0xFF), 24);
    return _mm_or_si128(rgb, alpha);
  }
  if (l0 == 2 && l1 == 1 && l2 == 0 && l3 == 16 &&
      l4 == 5 && l5 == 4 && l6 == 3 && l7 == 16 &&
      l8 == 8 && l9 == 7 && l10 == 6 && l11 == 16 &&
      l12 == 11 && l13 == 10 && l14 == 9 && l15 == 16) {
    __m128i p0 = a;
    __m128i p1 = _mm_srli_si128(a, 3);
    __m128i p2 = _mm_srli_si128(a, 6);
    __m128i p3 = _mm_srli_si128(a, 9);
    __m128i bgr = _mm_unpacklo_epi64(_mm_unpacklo_epi32(p0, p1), _mm_unpacklo_epi32(p2, p3));
    __m128i g = _mm_and_si128(bgr, _mm_set1_epi32(0x0000FF00));
    __m128i r = _mm_srli_epi32(_mm_and_si128(bgr, _mm_set1_epi32(0x00FF0000)), 16);
    __m128i bl = _mm_slli_epi32(_mm_and_si128(bgr, _mm_set1_epi32(0x000000FF)), 16);
    __m128i alpha = _mm_slli_epi32(_mm_set1_epi32(_mm_cvtsi128_si32(b) & 0xFF), 24);
    return _mm_or_si128(_mm_or_si128(g, alpha), _mm_or_si128(r, bl));
  }
  if (l0 == 2 && l1 == 1 && l2 == 0 && l3 == 3 &&
      l4 == 6 && l5 == 5 && l6 == 4 && l7 == 7 &&
      l8 == 10 && l9 == 9 && l10 == 8 && l11 == 11 &&
      l12 == 14 && l13 == 13 && l14 == 12 && l15 == 15) {
    __m128i ga = _mm_and_si128(a, _mm_set1_epi32((int)0xFF00FF00u));
    __m128i rb = _mm_and_si128(a, _mm_set1_epi32(0x00FF00FF));
    __m128i swp = _mm_or_si128(_mm_slli_epi32(rb, 16), _mm_srli_epi32(rb, 16));
    return _mm_or_si128(ga, swp);
  }
  return (simde_v128_t)__builtin_shuffle(
      (w2c_v16i8_t)(a), (w2c_v16i8_t)(b),
      (w2c_v16i8_t){(int8_t)l0,(int8_t)l1,(int8_t)l2,(int8_t)l3,
                    (int8_t)l4,(int8_t)l5,(int8_t)l6,(int8_t)l7,
                    (int8_t)l8,(int8_t)l9,(int8_t)l10,(int8_t)l11,
                    (int8_t)l12,(int8_t)l13,(int8_t)l14,(int8_t)l15});
}
#define simde_wasm_i8x16_shuffle(a, b, l0,l1,l2,l3,l4,l5,l6,l7,l8,l9,l10,l11,l12,l13,l14,l15) \
  w2c_sse2_shuffle_i8x16((a), (b), l0,l1,l2,l3,l4,l5,l6,l7,l8,l9,l10,l11,l12,l13,l14,l15)
#else
#define simde_wasm_i8x16_shuffle(a, b, l0,l1,l2,l3,l4,l5,l6,l7,l8,l9,l10,l11,l12,l13,l14,l15) \
  ((simde_v128_t)__builtin_shuffle( \
      (w2c_v16i8_t)(a), (w2c_v16i8_t)(b), \
      (w2c_v16i8_t){l0,l1,l2,l3,l4,l5,l6,l7,l8,l9,l10,l11,l12,l13,l14,l15}))
#endif
#else
W2C_SIMD_INLINE simde_v128_t simde_wasm_i8x16_shuffle(
    simde_v128_t a, simde_v128_t b,
    int l0, int l1, int l2, int l3, int l4, int l5, int l6, int l7,
    int l8, int l9, int l10, int l11, int l12, int l13, int l14, int l15) {
  const int idx[16] = {l0,l1,l2,l3,l4,l5,l6,l7,l8,l9,l10,l11,l12,l13,l14,l15};
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 16; ++i) {
    ur.u8[i] = (idx[i] < 16) ? ua.u8[idx[i]] : ub.u8[idx[i] - 16];
  }
  return ur.v;
}
#endif

W2C_SIMD_INLINE simde_v128_t simde_wasm_i8x16_swizzle(simde_v128_t a, simde_v128_t s) {
#if defined(W2C_SIMD_SSE2) && defined(__SSSE3__)
  __m128i mask = _mm_cmpgt_epi8(_mm_set1_epi8(16), _mm_max_epu8(s, _mm_setzero_si128()));
  /* In Wasm swizzle, any unsigned byte >= 16 produces 0. For pshufb, bit 7 = 1 produces 0. */
  __m128i hi = _mm_and_si128(s, _mm_set1_epi8((char)0xF0));
  __m128i zero_mask = _mm_cmpeq_epi8(hi, _mm_setzero_si128());
  __m128i ctrl = _mm_or_si128(s, _mm_andnot_si128(zero_mask, _mm_set1_epi8((char)0x80)));
  (void)mask;
  return _mm_shuffle_epi8(a, ctrl);
#elif defined(W2C_SIMD_NEON)
  return vqtbl1q_u8(a, s);
#else
  w2c_v128_u ua = w2c_to_u(a), us = w2c_to_u(s), ur;
  for (int i = 0; i < 16; ++i) {
    ur.u8[i] = (us.u8[i] < 16u) ? ua.u8[us.u8[i]] : 0u;
  }
  return ur.v;
#endif
}

/* --- Bitwise --- */

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_and(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_and_si128(a, b);
#elif defined(W2C_SIMD_NEON)
  return vandq_u8(a, b);
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  ur.u64[0] = ua.u64[0] & ub.u64[0];
  ur.u64[1] = ua.u64[1] & ub.u64[1];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_or(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_or_si128(a, b);
#elif defined(W2C_SIMD_NEON)
  return vorrq_u8(a, b);
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  ur.u64[0] = ua.u64[0] | ub.u64[0];
  ur.u64[1] = ua.u64[1] | ub.u64[1];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_xor(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_xor_si128(a, b);
#elif defined(W2C_SIMD_NEON)
  return veorq_u8(a, b);
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  ur.u64[0] = ua.u64[0] ^ ub.u64[0];
  ur.u64[1] = ua.u64[1] ^ ub.u64[1];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_not(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_xor_si128(a, _mm_set1_epi32(-1));
#elif defined(W2C_SIMD_NEON)
  return vmvnq_u8(a);
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  ur.u64[0] = ~ua.u64[0];
  ur.u64[1] = ~ua.u64[1];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_v128_bitselect(simde_v128_t a, simde_v128_t b, simde_v128_t c) {
#if defined(W2C_SIMD_SSE2)
  return _mm_or_si128(_mm_and_si128(a, c), _mm_andnot_si128(c, b));
#elif defined(W2C_SIMD_NEON)
  return vbslq_u8(c, a, b);
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), uc = w2c_to_u(c), ur;
  ur.u64[0] = (ua.u64[0] & uc.u64[0]) | (ub.u64[0] & ~uc.u64[0]);
  ur.u64[1] = (ua.u64[1] & uc.u64[1]) | (ub.u64[1] & ~uc.u64[1]);
  return ur.v;
#endif
}

W2C_SIMD_INLINE bool simde_wasm_v128_any_true(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_movemask_epi8(_mm_cmpeq_epi8(a, _mm_setzero_si128())) != 0xFFFF;
#elif defined(W2C_SIMD_NEON)
  return vmaxvq_u32(vreinterpretq_u32_u8(a)) != 0;
#else
  w2c_v128_u u = w2c_to_u(a);
  return (u.u64[0] | u.u64[1]) != 0;
#endif
}

/* --- Bitmasks --- */

W2C_SIMD_INLINE int32_t simde_wasm_i8x16_bitmask(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_movemask_epi8(a);
#else
  w2c_v128_u u = w2c_to_u(a);
  int32_t r = 0;
  for (int i = 0; i < 16; ++i) r |= ((u.i8[i] < 0) ? 1 : 0) << i;
  return r;
#endif
}

W2C_SIMD_INLINE int32_t simde_wasm_i16x8_bitmask(simde_v128_t a) {
  w2c_v128_u u = w2c_to_u(a);
  int32_t r = 0;
  for (int i = 0; i < 8; ++i) r |= ((u.i16[i] < 0) ? 1 : 0) << i;
  return r;
}

W2C_SIMD_INLINE int32_t simde_wasm_i32x4_bitmask(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_movemask_ps(_mm_castsi128_ps(a));
#else
  w2c_v128_u u = w2c_to_u(a);
  int32_t r = 0;
  for (int i = 0; i < 4; ++i) r |= ((u.i32[i] < 0) ? 1 : 0) << i;
  return r;
#endif
}

W2C_SIMD_INLINE int32_t simde_wasm_i64x2_bitmask(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_movemask_pd(_mm_castsi128_pd(a));
#else
  w2c_v128_u u = w2c_to_u(a);
  return ((u.i64[0] < 0) ? 1 : 0) | (((u.i64[1] < 0) ? 1 : 0) << 1);
#endif
}

/* --- Integer Arithmetic --- */

W2C_SIMD_INLINE simde_v128_t simde_wasm_i8x16_add(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_add_epi8(a, b);
#elif defined(W2C_SIMD_NEON)
  return vaddq_u8(a, b);
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 16; ++i) ur.u8[i] = (uint8_t)(ua.u8[i] + ub.u8[i]);
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_add(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_add_epi16(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s16(vaddq_s16(vreinterpretq_s16_u8(a), vreinterpretq_s16_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 8; ++i) ur.u16[i] = (uint16_t)(ua.u16[i] + ub.u16[i]);
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_sub(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_sub_epi16(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s16(vsubq_s16(vreinterpretq_s16_u8(a), vreinterpretq_s16_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 8; ++i) ur.u16[i] = (uint16_t)(ua.u16[i] - ub.u16[i]);
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_mul(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_mullo_epi16(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s16(vmulq_s16(vreinterpretq_s16_u8(a), vreinterpretq_s16_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 8; ++i) ur.u16[i] = (uint16_t)(ua.u16[i] * ub.u16[i]);
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_min(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_min_epi16(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s16(vminq_s16(vreinterpretq_s16_u8(a), vreinterpretq_s16_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 8; ++i) ur.i16[i] = ua.i16[i] < ub.i16[i] ? ua.i16[i] : ub.i16[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_max(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_max_epi16(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s16(vmaxq_s16(vreinterpretq_s16_u8(a), vreinterpretq_s16_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 8; ++i) ur.i16[i] = ua.i16[i] > ub.i16[i] ? ua.i16[i] : ub.i16[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_add(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_add_epi32(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s32(vaddq_s32(vreinterpretq_s32_u8(a), vreinterpretq_s32_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = ua.u32[i] + ub.u32[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_sub(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_sub_epi32(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s32(vsubq_s32(vreinterpretq_s32_u8(a), vreinterpretq_s32_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = ua.u32[i] - ub.u32[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_mul(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2) && defined(__SSE4_1__)
  return _mm_mullo_epi32(a, b);
#elif defined(W2C_SIMD_SSE2)
  __m128i p02 = _mm_mul_epu32(a, b);
  __m128i p13 = _mm_mul_epu32(_mm_srli_si128(a, 4), _mm_srli_si128(b, 4));
  return _mm_unpacklo_epi32(_mm_shuffle_epi32(p02, _MM_SHUFFLE(0, 0, 2, 0)),
                            _mm_shuffle_epi32(p13, _MM_SHUFFLE(0, 0, 2, 0)));
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s32(vmulq_s32(vreinterpretq_s32_u8(a), vreinterpretq_s32_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = ua.u32[i] * ub.u32[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_dot_i16x8(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_madd_epi16(a, b);
#elif defined(W2C_SIMD_NEON)
  int16x8_t sa = vreinterpretq_s16_u8(a), sb = vreinterpretq_s16_u8(b);
  int32x4_t lo = vmull_s16(vget_low_s16(sa), vget_low_s16(sb));
  int32x4_t hi = vmull_high_s16(sa, sb);
  return vreinterpretq_u8_s32(vpaddq_s32(lo, hi));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) {
    ur.i32[i] = (int32_t)ua.i16[2 * i] * (int32_t)ub.i16[2 * i] +
                (int32_t)ua.i16[2 * i + 1] * (int32_t)ub.i16[2 * i + 1];
  }
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_max(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2) && defined(__SSE4_1__)
  return _mm_max_epi32(a, b);
#elif defined(W2C_SIMD_SSE2)
  __m128i gt = _mm_cmpgt_epi32(a, b);
  return _mm_or_si128(_mm_and_si128(a, gt), _mm_andnot_si128(gt, b));
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s32(vmaxq_s32(vreinterpretq_s32_u8(a), vreinterpretq_s32_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) ur.i32[i] = ua.i32[i] > ub.i32[i] ? ua.i32[i] : ub.i32[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u32x4_min(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2) && defined(__SSE4_1__)
  return _mm_min_epu32(a, b);
#elif defined(W2C_SIMD_SSE2)
  __m128i sign = _mm_set1_epi32((int)0x80000000u);
  __m128i gt = _mm_cmpgt_epi32(_mm_xor_si128(a, sign), _mm_xor_si128(b, sign));
  return _mm_or_si128(_mm_and_si128(b, gt), _mm_andnot_si128(gt, a));
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vminq_u32(vreinterpretq_u32_u8(a), vreinterpretq_u32_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = ua.u32[i] < ub.u32[i] ? ua.u32[i] : ub.u32[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u32x4_max(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2) && defined(__SSE4_1__)
  return _mm_max_epu32(a, b);
#elif defined(W2C_SIMD_SSE2)
  __m128i sign = _mm_set1_epi32((int)0x80000000u);
  __m128i gt = _mm_cmpgt_epi32(_mm_xor_si128(a, sign), _mm_xor_si128(b, sign));
  return _mm_or_si128(_mm_and_si128(a, gt), _mm_andnot_si128(gt, b));
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vmaxq_u32(vreinterpretq_u32_u8(a), vreinterpretq_u32_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = ua.u32[i] > ub.u32[i] ? ua.u32[i] : ub.u32[i];
  return ur.v;
#endif
}

/* --- Comparisons --- */

W2C_SIMD_INLINE simde_v128_t simde_wasm_i8x16_ne(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_xor_si128(_mm_cmpeq_epi8(a, b), _mm_set1_epi32(-1));
#elif defined(W2C_SIMD_NEON)
  return vmvnq_u8(vceqq_u8(a, b));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 16; ++i) ur.u8[i] = (ua.u8[i] != ub.u8[i]) ? 0xFFu : 0u;
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_ne(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_xor_si128(_mm_cmpeq_epi16(a, b), _mm_set1_epi32(-1));
#elif defined(W2C_SIMD_NEON)
  return vmvnq_u8(vreinterpretq_u8_u16(vceqq_u16(vreinterpretq_u16_u8(a), vreinterpretq_u16_u8(b))));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 8; ++i) ur.u16[i] = (ua.u16[i] != ub.u16[i]) ? 0xFFFFu : 0u;
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_le(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_xor_si128(_mm_cmpgt_epi16(a, b), _mm_set1_epi32(-1));
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u16(vcleq_s16(vreinterpretq_s16_u8(a), vreinterpretq_s16_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 8; ++i) ur.u16[i] = (ua.i16[i] <= ub.i16[i]) ? 0xFFFFu : 0u;
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_gt(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_cmpgt_epi16(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u16(vcgtq_s16(vreinterpretq_s16_u8(a), vreinterpretq_s16_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 8; ++i) ur.u16[i] = (ua.i16[i] > ub.i16[i]) ? 0xFFFFu : 0u;
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_gt(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_cmpgt_epi32(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vcgtq_s32(vreinterpretq_s32_u8(a), vreinterpretq_s32_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = (ua.i32[i] > ub.i32[i]) ? 0xFFFFFFFFu : 0u;
  return ur.v;
#endif
}

/* --- Shifts (Wasm masks shift counts modulo lane bit-width) --- */

W2C_SIMD_INLINE simde_v128_t simde_wasm_u8x16_shr(simde_v128_t a, uint32_t s) {
  uint32_t sh = s & 7u;
#if defined(W2C_SIMD_SSE2)
  __m128i mask = _mm_set1_epi8((char)(uint8_t)(0xFFu >> sh));
  return _mm_and_si128(_mm_srli_epi16(a, (int)sh), mask);
#elif defined(W2C_SIMD_NEON)
  return vshlq_u8(a, vdupq_n_s8(-(int8_t)sh));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 16; ++i) ur.u8[i] = (uint8_t)(ua.u8[i] >> sh);
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_shl(simde_v128_t a, uint32_t s) {
  uint32_t sh = s & 15u;
#if defined(W2C_SIMD_SSE2)
  return _mm_slli_epi16(a, (int)sh);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u16(vshlq_u16(vreinterpretq_u16_u8(a), vdupq_n_s16((int16_t)sh)));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 8; ++i) ur.u16[i] = (uint16_t)(ua.u16[i] << sh);
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u16x8_shr(simde_v128_t a, uint32_t s) {
  uint32_t sh = s & 15u;
#if defined(W2C_SIMD_SSE2)
  return _mm_srli_epi16(a, (int)sh);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u16(vshlq_u16(vreinterpretq_u16_u8(a), vdupq_n_s16(-(int16_t)sh)));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 8; ++i) ur.u16[i] = (uint16_t)(ua.u16[i] >> sh);
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_shl(simde_v128_t a, uint32_t s) {
  uint32_t sh = s & 31u;
#if defined(W2C_SIMD_SSE2)
  return _mm_slli_epi32(a, (int)sh);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vshlq_u32(vreinterpretq_u32_u8(a), vdupq_n_s32((int32_t)sh)));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = ua.u32[i] << sh;
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_shr(simde_v128_t a, uint32_t s) {
  uint32_t sh = s & 31u;
#if defined(W2C_SIMD_SSE2)
  return _mm_srai_epi32(a, (int)sh);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s32(vshlq_s32(vreinterpretq_s32_u8(a), vdupq_n_s32(-(int32_t)sh)));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 4; ++i) ur.i32[i] = ua.i32[i] >> sh;
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u32x4_shr(simde_v128_t a, uint32_t s) {
  uint32_t sh = s & 31u;
#if defined(W2C_SIMD_SSE2)
  return _mm_srli_epi32(a, (int)sh);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vshlq_u32(vreinterpretq_u32_u8(a), vdupq_n_s32(-(int32_t)sh)));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = ua.u32[i] >> sh;
  return ur.v;
#endif
}

/* --- Narrowing (saturating) --- */

W2C_SIMD_INLINE simde_v128_t simde_wasm_i8x16_narrow_i16x8(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_packs_epi16(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s8(vcombine_s8(vqmovn_s16(vreinterpretq_s16_u8(a)),
                                         vqmovn_s16(vreinterpretq_s16_u8(b))));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 8; ++i) {
    int16_t x = ua.i16[i]; ur.i8[i] = (int8_t)(x < -128 ? -128 : (x > 127 ? 127 : x));
    int16_t y = ub.i16[i]; ur.i8[i + 8] = (int8_t)(y < -128 ? -128 : (y > 127 ? 127 : y));
  }
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u8x16_narrow_i16x8(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_packus_epi16(a, b);
#elif defined(W2C_SIMD_NEON)
  return vcombine_u8(vqmovun_s16(vreinterpretq_s16_u8(a)),
                     vqmovun_s16(vreinterpretq_s16_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 8; ++i) {
    int16_t x = ua.i16[i]; ur.u8[i] = (uint8_t)(x < 0 ? 0 : (x > 255 ? 255 : x));
    int16_t y = ub.i16[i]; ur.u8[i + 8] = (uint8_t)(y < 0 ? 0 : (y > 255 ? 255 : y));
  }
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_narrow_i32x4(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_packs_epi32(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s16(vcombine_s16(vqmovn_s32(vreinterpretq_s32_u8(a)),
                                           vqmovn_s32(vreinterpretq_s32_u8(b))));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) {
    int32_t x = ua.i32[i]; ur.i16[i] = (int16_t)(x < -32768 ? -32768 : (x > 32767 ? 32767 : x));
    int32_t y = ub.i32[i]; ur.i16[i + 4] = (int16_t)(y < -32768 ? -32768 : (y > 32767 ? 32767 : y));
  }
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u16x8_narrow_i32x4(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2) && defined(__SSE4_1__)
  return _mm_packus_epi32(a, b);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u16(vcombine_u16(vqmovun_s32(vreinterpretq_s32_u8(a)),
                                           vqmovun_s32(vreinterpretq_s32_u8(b))));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) {
    int32_t x = ua.i32[i]; ur.u16[i] = (uint16_t)(x < 0 ? 0 : (x > 65535 ? 65535 : x));
    int32_t y = ub.i32[i]; ur.u16[i + 4] = (uint16_t)(y < 0 ? 0 : (y > 65535 ? 65535 : y));
  }
  return ur.v;
#endif
}

/* --- Extending --- */

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_extend_low_i8x16(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
#if defined(__SSE4_1__)
  return _mm_cvtepi8_epi16(a);
#else
  return _mm_srai_epi16(_mm_unpacklo_epi8(a, a), 8);
#endif
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s16(vmovl_s8(vget_low_s8(vreinterpretq_s8_u8(a))));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 8; ++i) ur.i16[i] = (int16_t)ua.i8[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_extend_high_i8x16(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_srai_epi16(_mm_unpackhi_epi8(a, a), 8);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s16(vmovl_high_s8(vreinterpretq_s8_u8(a)));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 8; ++i) ur.i16[i] = (int16_t)ua.i8[i + 8];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u16x8_extend_low_u8x16(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_unpacklo_epi8(a, _mm_setzero_si128());
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u16(vmovl_u8(vget_low_u8(a)));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 8; ++i) ur.u16[i] = (uint16_t)ua.u8[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u16x8_extend_high_u8x16(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_unpackhi_epi8(a, _mm_setzero_si128());
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u16(vmovl_high_u8(a));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 8; ++i) ur.u16[i] = (uint16_t)ua.u8[i + 8];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_extend_low_i16x8(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
#if defined(__SSE4_1__)
  return _mm_cvtepi16_epi32(a);
#else
  return _mm_srai_epi32(_mm_unpacklo_epi16(a, a), 16);
#endif
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s32(vmovl_s16(vget_low_s16(vreinterpretq_s16_u8(a))));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 4; ++i) ur.i32[i] = (int32_t)ua.i16[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_extend_high_i16x8(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_srai_epi32(_mm_unpackhi_epi16(a, a), 16);
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s32(vmovl_high_s16(vreinterpretq_s16_u8(a)));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 4; ++i) ur.i32[i] = (int32_t)ua.i16[i + 4];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u32x4_extend_low_u16x8(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_unpacklo_epi16(a, _mm_setzero_si128());
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vmovl_u16(vget_low_u16(vreinterpretq_u16_u8(a))));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = (uint32_t)ua.u16[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u32x4_extend_high_u16x8(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_unpackhi_epi16(a, _mm_setzero_si128());
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vmovl_high_u16(vreinterpretq_u16_u8(a)));
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = (uint32_t)ua.u16[i + 4];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i64x2_extend_low_i32x4(simde_v128_t a) {
  w2c_v128_u ua = w2c_to_u(a), ur;
  ur.i64[0] = (int64_t)ua.i32[0];
  ur.i64[1] = (int64_t)ua.i32[1];
  return ur.v;
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i64x2_extend_high_i32x4(simde_v128_t a) {
  w2c_v128_u ua = w2c_to_u(a), ur;
  ur.i64[0] = (int64_t)ua.i32[2];
  ur.i64[1] = (int64_t)ua.i32[3];
  return ur.v;
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u64x2_extend_low_u32x4(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_unpacklo_epi32(a, _mm_setzero_si128());
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  ur.u64[0] = (uint64_t)ua.u32[0];
  ur.u64[1] = (uint64_t)ua.u32[1];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u64x2_extend_high_u32x4(simde_v128_t a) {
#if defined(W2C_SIMD_SSE2)
  return _mm_unpackhi_epi32(a, _mm_setzero_si128());
#else
  w2c_v128_u ua = w2c_to_u(a), ur;
  ur.u64[0] = (uint64_t)ua.u32[2];
  ur.u64[1] = (uint64_t)ua.u32[3];
  return ur.v;
#endif
}

/* --- Extending Multiplies --- */

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_extmul_low_i8x16(simde_v128_t a, simde_v128_t b) {
  return simde_wasm_i16x8_mul(simde_wasm_i16x8_extend_low_i8x16(a), simde_wasm_i16x8_extend_low_i8x16(b));
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i16x8_extmul_high_i8x16(simde_v128_t a, simde_v128_t b) {
  return simde_wasm_i16x8_mul(simde_wasm_i16x8_extend_high_i8x16(a), simde_wasm_i16x8_extend_high_i8x16(b));
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u16x8_extmul_low_u8x16(simde_v128_t a, simde_v128_t b) {
  return simde_wasm_i16x8_mul(simde_wasm_u16x8_extend_low_u8x16(a), simde_wasm_u16x8_extend_low_u8x16(b));
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u16x8_extmul_high_u8x16(simde_v128_t a, simde_v128_t b) {
  return simde_wasm_i16x8_mul(simde_wasm_u16x8_extend_high_u8x16(a), simde_wasm_u16x8_extend_high_u8x16(b));
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_extmul_low_i16x8(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_unpacklo_epi16(_mm_mullo_epi16(a, b), _mm_mulhi_epi16(a, b));
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s32(vmull_s16(vget_low_s16(vreinterpretq_s16_u8(a)),
                                        vget_low_s16(vreinterpretq_s16_u8(b))));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) ur.i32[i] = (int32_t)ua.i16[i] * (int32_t)ub.i16[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_extmul_high_i16x8(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_unpackhi_epi16(_mm_mullo_epi16(a, b), _mm_mulhi_epi16(a, b));
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_s32(vmull_high_s16(vreinterpretq_s16_u8(a), vreinterpretq_s16_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) ur.i32[i] = (int32_t)ua.i16[i + 4] * (int32_t)ub.i16[i + 4];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u32x4_extmul_low_u16x8(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_unpacklo_epi16(_mm_mullo_epi16(a, b), _mm_mulhi_epu16(a, b));
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vmull_u16(vget_low_u16(vreinterpretq_u16_u8(a)),
                                        vget_low_u16(vreinterpretq_u16_u8(b))));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = (uint32_t)ua.u16[i] * (uint32_t)ub.u16[i];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u32x4_extmul_high_u16x8(simde_v128_t a, simde_v128_t b) {
#if defined(W2C_SIMD_SSE2)
  return _mm_unpackhi_epi16(_mm_mullo_epi16(a, b), _mm_mulhi_epu16(a, b));
#elif defined(W2C_SIMD_NEON)
  return vreinterpretq_u8_u32(vmull_high_u16(vreinterpretq_u16_u8(a), vreinterpretq_u16_u8(b)));
#else
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  for (int i = 0; i < 4; ++i) ur.u32[i] = (uint32_t)ua.u16[i + 4] * (uint32_t)ub.u16[i + 4];
  return ur.v;
#endif
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i64x2_extmul_low_i32x4(simde_v128_t a, simde_v128_t b) {
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  ur.i64[0] = (int64_t)ua.i32[0] * (int64_t)ub.i32[0];
  ur.i64[1] = (int64_t)ua.i32[1] * (int64_t)ub.i32[1];
  return ur.v;
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i64x2_extmul_high_i32x4(simde_v128_t a, simde_v128_t b) {
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  ur.i64[0] = (int64_t)ua.i32[2] * (int64_t)ub.i32[2];
  ur.i64[1] = (int64_t)ua.i32[3] * (int64_t)ub.i32[3];
  return ur.v;
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u64x2_extmul_low_u32x4(simde_v128_t a, simde_v128_t b) {
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  ur.u64[0] = (uint64_t)ua.u32[0] * (uint64_t)ub.u32[0];
  ur.u64[1] = (uint64_t)ua.u32[1] * (uint64_t)ub.u32[1];
  return ur.v;
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u64x2_extmul_high_u32x4(simde_v128_t a, simde_v128_t b) {
  w2c_v128_u ua = w2c_to_u(a), ub = w2c_to_u(b), ur;
  ur.u64[0] = (uint64_t)ua.u32[2] * (uint64_t)ub.u32[2];
  ur.u64[1] = (uint64_t)ua.u32[3] * (uint64_t)ub.u32[3];
  return ur.v;
}

/* --- Float Conversions (used by wasm2c SIMD preamble helpers) --- */

W2C_SIMD_INLINE simde_v128_t simde_wasm_f32x4_demote_f64x2_zero(simde_v128_t a) {
  w2c_v128_u ua = w2c_to_u(a), ur;
  ur.f32[0] = (float)ua.f64[0];
  ur.f32[1] = (float)ua.f64[1];
  ur.f32[2] = 0.0f;
  ur.f32[3] = 0.0f;
  return ur.v;
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_f64x2_promote_low_f32x4(simde_v128_t a) {
  w2c_v128_u ua = w2c_to_u(a), ur;
  ur.f64[0] = (double)ua.f32[0];
  ur.f64[1] = (double)ua.f32[1];
  return ur.v;
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_f64x2_convert_low_i32x4(simde_v128_t a) {
  w2c_v128_u ua = w2c_to_u(a), ur;
  ur.f64[0] = (double)ua.i32[0];
  ur.f64[1] = (double)ua.i32[1];
  return ur.v;
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_f64x2_convert_low_u32x4(simde_v128_t a) {
  w2c_v128_u ua = w2c_to_u(a), ur;
  ur.f64[0] = (double)ua.u32[0];
  ur.f64[1] = (double)ua.u32[1];
  return ur.v;
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_i32x4_trunc_sat_f64x2_zero(simde_v128_t a) {
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 2; ++i) {
    double d = ua.f64[i];
    if (isnan(d)) ur.i32[i] = 0;
    else if (d >= 2147483647.0) ur.i32[i] = INT32_MAX;
    else if (d <= -2147483648.0) ur.i32[i] = INT32_MIN;
    else ur.i32[i] = (int32_t)d;
  }
  ur.i32[2] = 0;
  ur.i32[3] = 0;
  return ur.v;
}

W2C_SIMD_INLINE simde_v128_t simde_wasm_u32x4_trunc_sat_f64x2_zero(simde_v128_t a) {
  w2c_v128_u ua = w2c_to_u(a), ur;
  for (int i = 0; i < 2; ++i) {
    double d = ua.f64[i];
    if (isnan(d) || d <= 0.0) ur.u32[i] = 0u;
    else if (d >= 4294967295.0) ur.u32[i] = UINT32_MAX;
    else ur.u32[i] = (uint32_t)d;
  }
  ur.u32[2] = 0u;
  ur.u32[3] = 0u;
  return ur.v;
}

#endif /* WASM_RT_SIMDE_WASM_SIMD128_H_ */
