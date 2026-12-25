// =============================================================================
// SYNWAVE - include/synwave/dabmod/simd.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Four single precision values handled at once, for the transforms and the filter: SSE2 on x86, NEON on ARM64 and plain
// C++ elsewhere or when SYNWAVE_DABMOD_NO_SIMD is defined. Every value is computed the same way in the three.
#pragma once

#include <cmath>
#include <cstddef>

#if !defined(SYNWAVE_DABMOD_NO_SIMD) && (defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2))
#define SYNWAVE_SIMD_SSE2 1
#include <emmintrin.h>
#elif !defined(SYNWAVE_DABMOD_NO_SIMD) && (defined(__aarch64__) || defined(_M_ARM64))
#define SYNWAVE_SIMD_NEON 1
#include <arm_neon.h>
#endif

namespace synwave::rf::dabmod::simd {

#if defined(SYNWAVE_SIMD_SSE2)

constexpr const char* kName = "sse2";

struct F4 {
    __m128 v;
};
inline F4 load(const float* p) { return {_mm_loadu_ps(p)}; }
inline void store(float* p, F4 a) { _mm_storeu_ps(p, a.v); }
inline F4 set1(float x) { return {_mm_set1_ps(x)}; }
inline F4 operator+(F4 a, F4 b) { return {_mm_add_ps(a.v, b.v)}; }
inline F4 operator-(F4 a, F4 b) { return {_mm_sub_ps(a.v, b.v)}; }
inline F4 operator*(F4 a, F4 b) { return {_mm_mul_ps(a.v, b.v)}; }
inline F4 operator/(F4 a, F4 b) { return {_mm_div_ps(a.v, b.v)}; }
inline F4 max(F4 a, F4 b) { return {_mm_max_ps(a.v, b.v)}; }
inline F4 sqrt(F4 a) { return {_mm_sqrt_ps(a.v)}; }
// a0 b0 c0 d0 a1 b1 c1 d1 ... : sixteen values.
inline void store4(float* p, F4 a, F4 b, F4 c, F4 d) {
    _MM_TRANSPOSE4_PS(a.v, b.v, c.v, d.v);
    _mm_storeu_ps(p, a.v);
    _mm_storeu_ps(p + 4, b.v);
    _mm_storeu_ps(p + 8, c.v);
    _mm_storeu_ps(p + 12, d.v);
}
// a0 b0 a1 b1 a2 b2 a3 b3: eight values.
inline void store2(float* p, F4 a, F4 b) {
    _mm_storeu_ps(p, _mm_unpacklo_ps(a.v, b.v));
    _mm_storeu_ps(p + 4, _mm_unpackhi_ps(a.v, b.v));
}

#elif defined(SYNWAVE_SIMD_NEON)

constexpr const char* kName = "neon";

struct F4 {
    float32x4_t v;
};
inline F4 load(const float* p) { return {vld1q_f32(p)}; }
inline void store(float* p, F4 a) { vst1q_f32(p, a.v); }
inline F4 set1(float x) { return {vdupq_n_f32(x)}; }
inline F4 operator+(F4 a, F4 b) { return {vaddq_f32(a.v, b.v)}; }
inline F4 operator-(F4 a, F4 b) { return {vsubq_f32(a.v, b.v)}; }
inline F4 operator*(F4 a, F4 b) { return {vmulq_f32(a.v, b.v)}; }
inline F4 operator/(F4 a, F4 b) { return {vdivq_f32(a.v, b.v)}; }
inline F4 max(F4 a, F4 b) { return {vmaxq_f32(a.v, b.v)}; }
inline F4 sqrt(F4 a) { return {vsqrtq_f32(a.v)}; }
inline void store4(float* p, F4 a, F4 b, F4 c, F4 d) {
    const float32x4x4_t all{{a.v, b.v, c.v, d.v}};
    vst4q_f32(p, all);
}
inline void store2(float* p, F4 a, F4 b) {
    const float32x4x2_t both{{a.v, b.v}};
    vst2q_f32(p, both);
}

#else

constexpr const char* kName = "none";

struct F4 {
    float v[4];
};
template <class Op>
inline F4 each(F4 a, F4 b, Op op) {
    return {{op(a.v[0], b.v[0]), op(a.v[1], b.v[1]), op(a.v[2], b.v[2]), op(a.v[3], b.v[3])}};
}
inline F4 load(const float* p) { return {{p[0], p[1], p[2], p[3]}}; }
inline void store(float* p, F4 a) {
    for (std::size_t i = 0; i < 4; ++i) p[i] = a.v[i];
}
inline F4 set1(float x) { return {{x, x, x, x}}; }
inline F4 operator+(F4 a, F4 b) { return each(a, b, [](float x, float y) { return x + y; }); }
inline F4 operator-(F4 a, F4 b) { return each(a, b, [](float x, float y) { return x - y; }); }
inline F4 operator*(F4 a, F4 b) { return each(a, b, [](float x, float y) { return x * y; }); }
inline F4 operator/(F4 a, F4 b) { return each(a, b, [](float x, float y) { return x / y; }); }
inline F4 max(F4 a, F4 b) { return each(a, b, [](float x, float y) { return x > y ? x : y; }); }
inline F4 sqrt(F4 a) { return each(a, a, [](float x, float) { return std::sqrt(x); }); }
inline void store4(float* p, F4 a, F4 b, F4 c, F4 d) {
    for (std::size_t i = 0; i < 4; ++i) {
        p[4 * i] = a.v[i];
        p[4 * i + 1] = b.v[i];
        p[4 * i + 2] = c.v[i];
        p[4 * i + 3] = d.v[i];
    }
}
inline void store2(float* p, F4 a, F4 b) {
    for (std::size_t i = 0; i < 4; ++i) {
        p[2 * i] = a.v[i];
        p[2 * i + 1] = b.v[i];
    }
}

#endif

}  // namespace synwave::rf::dabmod::simd
