/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vector arithmetic for vertex processing on the processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define XDDM_SIMD_NONE 0
#define XDDM_SIMD_3DNOW 1
#define XDDM_SIMD_SSE 2
#define XDDM_SIMD_SSE2 3

#ifndef XDDM_SIMD
#define XDDM_SIMD XDDM_SIMD_NONE
#endif

#if XDDM_SIMD == XDDM_SIMD_SSE
#include <xmmintrin.h>
#elif XDDM_SIMD == XDDM_SIMD_SSE2
#include <emmintrin.h>
#endif

#if XDDM_SIMD == XDDM_SIMD_3DNOW
#define NOW_CLOBBERS "memory", "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)"
#define NOW_BINARY(name, operation) \
static inline void name(float *out, const float *a, const float *b) \
{ \
    __asm__ __volatile__( \
        "movq (%1), %%mm0\n\t" \
        "movq 8(%1), %%mm1\n\t" \
        operation " (%2), %%mm0\n\t" \
        operation " 8(%2), %%mm1\n\t" \
        "movq %%mm0, (%0)\n\t" \
        "movq %%mm1, 8(%0)\n\t" \
        "femms" \
        : : "r" (out), "r" (a), "r" (b) : NOW_CLOBBERS); \
}
#endif

static inline float dot3(const float *a, const float *b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static inline float dot4(const float *a, const float *b)
{
    return dot3(a, b) + a[3] * b[3];
}

#if XDDM_SIMD >= XDDM_SIMD_SSE
static inline void add4(float *out, const float *a, const float *b)
{
    _mm_storeu_ps(out, _mm_add_ps(_mm_loadu_ps(a), _mm_loadu_ps(b)));
}

static inline void subtract4(float *out, const float *a, const float *b)
{
    _mm_storeu_ps(out, _mm_sub_ps(_mm_loadu_ps(a), _mm_loadu_ps(b)));
}

static inline void multiply4(float *out, const float *a, const float *b)
{
    _mm_storeu_ps(out, _mm_mul_ps(_mm_loadu_ps(a), _mm_loadu_ps(b)));
}

static inline void multiply_add4(float *out, const float *a, const float *b, const float *c)
{
    _mm_storeu_ps(out, _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(a), _mm_loadu_ps(b)), _mm_loadu_ps(c)));
}

static inline void add_scaled4(float *out, const float *value, float scale)
{
    _mm_storeu_ps(out, _mm_add_ps(_mm_loadu_ps(out), _mm_mul_ps(_mm_loadu_ps(value), _mm_set1_ps(scale))));
}

static inline void transform4(float *out, const float *v, const float *m)
{
    __m128 sum = _mm_mul_ps(_mm_set1_ps(v[0]), _mm_loadu_ps(m));

    sum = _mm_add_ps(sum, _mm_mul_ps(_mm_set1_ps(v[1]), _mm_loadu_ps(m + 4)));
    sum = _mm_add_ps(sum, _mm_mul_ps(_mm_set1_ps(v[2]), _mm_loadu_ps(m + 8)));
    _mm_storeu_ps(out, _mm_add_ps(sum, _mm_mul_ps(_mm_set1_ps(v[3]), _mm_loadu_ps(m + 12))));
}
#elif XDDM_SIMD == XDDM_SIMD_3DNOW
NOW_BINARY(add4, "pfadd")
NOW_BINARY(subtract4, "pfsub")
NOW_BINARY(multiply4, "pfmul")

static inline void multiply_add4(float *out, const float *a, const float *b, const float *c)
{
    __asm__ __volatile__(
        "movq (%1), %%mm0\n\t"
        "movq 8(%1), %%mm1\n\t"
        "pfmul (%2), %%mm0\n\t"
        "pfmul 8(%2), %%mm1\n\t"
        "pfadd (%3), %%mm0\n\t"
        "pfadd 8(%3), %%mm1\n\t"
        "movq %%mm0, (%0)\n\t"
        "movq %%mm1, 8(%0)\n\t"
        "femms"
        : : "r" (out), "r" (a), "r" (b), "r" (c) : NOW_CLOBBERS);
}

static inline void add_scaled4(float *out, const float *value, float scale)
{
    __asm__ __volatile__(
        "movd (%2), %%mm2\n\t"
        "punpckldq %%mm2, %%mm2\n\t"
        "movq (%1), %%mm0\n\t"
        "movq 8(%1), %%mm1\n\t"
        "pfmul %%mm2, %%mm0\n\t"
        "pfmul %%mm2, %%mm1\n\t"
        "pfadd (%0), %%mm0\n\t"
        "pfadd 8(%0), %%mm1\n\t"
        "movq %%mm0, (%0)\n\t"
        "movq %%mm1, 8(%0)\n\t"
        "femms"
        : : "r" (out), "r" (value), "r" (&scale) : NOW_CLOBBERS);
}

static inline void transform4(float *out, const float *v, const float *m)
{
    __asm__ __volatile__(
        "movq (%1), %%mm0\n\t"
        "movq 8(%1), %%mm2\n\t"
        "movq %%mm0, %%mm1\n\t"
        "movq %%mm2, %%mm3\n\t"
        "punpckldq %%mm0, %%mm0\n\t"
        "punpckhdq %%mm1, %%mm1\n\t"
        "punpckldq %%mm2, %%mm2\n\t"
        "punpckhdq %%mm3, %%mm3\n\t"
        "movq %%mm0, %%mm4\n\t"
        "movq %%mm1, %%mm5\n\t"
        "movq %%mm2, %%mm6\n\t"
        "movq %%mm3, %%mm7\n\t"
        "pfmul (%2), %%mm0\n\t"
        "pfmul 8(%2), %%mm4\n\t"
        "pfmul 16(%2), %%mm1\n\t"
        "pfmul 24(%2), %%mm5\n\t"
        "pfmul 32(%2), %%mm2\n\t"
        "pfmul 40(%2), %%mm6\n\t"
        "pfmul 48(%2), %%mm3\n\t"
        "pfmul 56(%2), %%mm7\n\t"
        "pfadd %%mm1, %%mm0\n\t"
        "pfadd %%mm5, %%mm4\n\t"
        "pfadd %%mm2, %%mm0\n\t"
        "pfadd %%mm6, %%mm4\n\t"
        "pfadd %%mm3, %%mm0\n\t"
        "pfadd %%mm7, %%mm4\n\t"
        "movq %%mm0, (%0)\n\t"
        "movq %%mm4, 8(%0)\n\t"
        "femms"
        : : "r" (out), "r" (v), "r" (m) : NOW_CLOBBERS);
}
#else
static inline void add4(float *out, const float *a, const float *b)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = a[i] + b[i];
}

static inline void subtract4(float *out, const float *a, const float *b)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = a[i] - b[i];
}

static inline void multiply4(float *out, const float *a, const float *b)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = a[i] * b[i];
}

static inline void multiply_add4(float *out, const float *a, const float *b, const float *c)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = a[i] * b[i] + c[i];
}

static inline void add_scaled4(float *out, const float *value, float scale)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] += value[i] * scale;
}

static inline void transform4(float *out, const float *v, const float *m)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = v[0] * m[i] + v[1] * m[4 + i] + v[2] * m[8 + i] + v[3] * m[12 + i];
}
#endif

#if XDDM_SIMD >= XDDM_SIMD_SSE
static inline void copy4(float *out, const float *a)
{
    _mm_storeu_ps(out, _mm_loadu_ps(a));
}

static inline void replicate(float *out, float value)
{
    _mm_storeu_ps(out, _mm_set1_ps(value));
}

static inline void swizzle4(float *out, const float *a, const BYTE *swizzle)
{
    _mm_storeu_ps(out, _mm_setr_ps(a[swizzle[0]], a[swizzle[1]], a[swizzle[2]], a[swizzle[3]]));
}

static inline void absolute4(float *out, const float *a)
{
    _mm_storeu_ps(out, _mm_andnot_ps(_mm_set1_ps(-0.0f), _mm_loadu_ps(a)));
}

static inline void negate4(float *out, const float *a)
{
    _mm_storeu_ps(out, _mm_xor_ps(_mm_set1_ps(-0.0f), _mm_loadu_ps(a)));
}

static inline void minimum4(float *out, const float *a, const float *b)
{
    _mm_storeu_ps(out, _mm_min_ps(_mm_loadu_ps(a), _mm_loadu_ps(b)));
}

static inline void maximum4(float *out, const float *a, const float *b)
{
    const __m128 x = _mm_loadu_ps(a), y = _mm_loadu_ps(b), mask = _mm_cmpge_ps(x, y);

    _mm_storeu_ps(out, _mm_or_ps(_mm_and_ps(mask, x), _mm_andnot_ps(mask, y)));
}

static inline void less4(float *out, const float *a, const float *b)
{
    _mm_storeu_ps(out, _mm_and_ps(_mm_cmplt_ps(_mm_loadu_ps(a), _mm_loadu_ps(b)), _mm_set1_ps(1.0f)));
}

static inline void not_less4(float *out, const float *a, const float *b)
{
    _mm_storeu_ps(out, _mm_and_ps(_mm_cmpge_ps(_mm_loadu_ps(a), _mm_loadu_ps(b)), _mm_set1_ps(1.0f)));
}

static inline void saturate4(float *out, const float *a)
{
    _mm_storeu_ps(out, _mm_min_ps(_mm_max_ps(_mm_loadu_ps(a), _mm_setzero_ps()), _mm_set1_ps(1.0f)));
}
#else
static inline void copy4(float *out, const float *a)
{
    memcpy(out, a, 4 * sizeof(*out));
}

static inline void replicate(float *out, float value)
{
    out[0] = out[1] = out[2] = out[3] = value;
}

static inline void swizzle4(float *out, const float *a, const BYTE *swizzle)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = a[swizzle[i]];
}

static inline void absolute4(float *out, const float *a)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = fabsf(a[i]);
}

static inline void negate4(float *out, const float *a)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = -a[i];
}

static inline void minimum4(float *out, const float *a, const float *b)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = a[i] < b[i] ? a[i] : b[i];
}

static inline void maximum4(float *out, const float *a, const float *b)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = a[i] >= b[i] ? a[i] : b[i];
}

static inline void less4(float *out, const float *a, const float *b)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = a[i] < b[i] ? 1.0f : 0.0f;
}

static inline void not_less4(float *out, const float *a, const float *b)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = a[i] >= b[i] ? 1.0f : 0.0f;
}

static inline void saturate4(float *out, const float *a)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = a[i] > 0.0f ? min(a[i], 1.0f) : 0.0f;
}
#endif

#if XDDM_SIMD == XDDM_SIMD_SSE2
static inline DWORD pack_colour(float r, float g, float b, float a)
{
    const __m128 value = _mm_min_ps(_mm_max_ps(_mm_setr_ps(b, g, r, a), _mm_setzero_ps()), _mm_set1_ps(1.0f));
    const __m128i words = _mm_packs_epi32(_mm_cvtps_epi32(_mm_mul_ps(value, _mm_set1_ps(255.0f))), _mm_setzero_si128());

    return _mm_cvtsi128_si32(_mm_packus_epi16(words, words));
}
#endif
