/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mipmap generation on the processor for XDDM display drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wined3d_private.h"
#include "xddm_mipmap.h"

#ifdef XDDM_SIMD_VERSIONS
#include <emmintrin.h>
#endif

enum mipmap_kind
{
    MIPMAP_UNSUPPORTED,
    MIPMAP_BYTES,
    MIPMAP_WORDS,
    MIPMAP_HALVES,
    MIPMAP_FLOATS,
    MIPMAP_FIELDS,
};

struct mipmap_field
{
    unsigned int offset;
    DWORD mask;
};

static enum mipmap_kind mipmap_kind(const struct wined3d_format *format)
{
    switch (format->id)
    {
        case WINED3DFMT_B8G8R8A8_UNORM:
        case WINED3DFMT_B8G8R8X8_UNORM:
        case WINED3DFMT_R8G8B8A8_UNORM:
        case WINED3DFMT_R8G8B8X8_UNORM:
        case WINED3DFMT_B8G8R8_UNORM:
        case WINED3DFMT_A8_UNORM:
        case WINED3DFMT_L8_UNORM:
        case WINED3DFMT_L8A8_UNORM:
            return MIPMAP_BYTES;

        case WINED3DFMT_L16_UNORM:
        case WINED3DFMT_R16G16_UNORM:
        case WINED3DFMT_R16G16B16A16_UNORM:
            return MIPMAP_WORDS;

        case WINED3DFMT_R16_FLOAT:
        case WINED3DFMT_R16G16_FLOAT:
        case WINED3DFMT_R16G16B16A16_FLOAT:
            return MIPMAP_HALVES;

        case WINED3DFMT_R32_FLOAT:
        case WINED3DFMT_R32G32_FLOAT:
        case WINED3DFMT_R32G32B32A32_FLOAT:
            return MIPMAP_FLOATS;

        case WINED3DFMT_B5G6R5_UNORM:
        case WINED3DFMT_B5G5R5X1_UNORM:
        case WINED3DFMT_B5G5R5A1_UNORM:
        case WINED3DFMT_B4G4R4A4_UNORM:
        case WINED3DFMT_B4G4R4X4_UNORM:
        case WINED3DFMT_B2G3R3_UNORM:
        case WINED3DFMT_B2G3R3A8_UNORM:
        case WINED3DFMT_B10G10R10A2_UNORM:
        case WINED3DFMT_R10G10B10A2_UNORM:
        case WINED3DFMT_L4A4_UNORM:
            return MIPMAP_FIELDS;

        default:
            return MIPMAP_UNSUPPORTED;
    }
}

static unsigned int mipmap_fields(const struct wined3d_format *format, struct mipmap_field *fields)
{
    const DWORD sizes[] = { format->red_size, format->green_size, format->blue_size, format->alpha_size };
    const DWORD offsets[] = { format->red_offset, format->green_offset, format->blue_offset, format->alpha_offset };
    unsigned int i, count = 0;

    if (format->id == WINED3DFMT_L4A4_UNORM)
    {
        fields[0].offset = 0;
        fields[1].offset = 4;
        fields[0].mask = fields[1].mask = 0xf;
        return 2;
    }
    for (i = 0; i < ARRAY_SIZE(sizes); ++i)
    {
        if (!sizes[i])
            continue;
        fields[count].offset = offsets[i];
        fields[count++].mask = (1u << sizes[i]) - 1;
    }
    return count;
}

static DWORD average_dwords(DWORD a, DWORD b, DWORD c, DWORD d)
{
    DWORD even = (a & 0xff00ff) + (b & 0xff00ff) + (c & 0xff00ff) + (d & 0xff00ff) + 0x20002;
    DWORD odd = (a >> 8 & 0xff00ff) + (b >> 8 & 0xff00ff) + (c >> 8 & 0xff00ff) + (d >> 8 & 0xff00ff) + 0x20002;

    return (even >> 2 & 0xff00ff) | (odd << 6 & 0xff00ff00);
}

static void average_dword_row(const BYTE *top, const BYTE *bottom, unsigned int right, BYTE *out, unsigned int width)
{
    const DWORD *a = (const DWORD *)top, *b = (const DWORD *)bottom;
    DWORD *target = (DWORD *)out;
    unsigned int x;

    for (x = 0; x < width; ++x, a += 2, b += 2)
        target[x] = average_dwords(a[0], a[right], b[0], b[right]);
}

typedef void (*average_row_func)(const BYTE *top, const BYTE *bottom, unsigned int right, BYTE *out,
        unsigned int width);

#ifdef XDDM_SIMD_VERSIONS
static void average_dword_row_mmx(const BYTE *top, const BYTE *bottom, unsigned int right, BYTE *out, unsigned int width)
{
    static const WORD rounding[4] = {2, 2, 2, 2};

    if (!right)
    {
        average_dword_row(top, bottom, right, out, width);
        return;
    }
    __asm__ __volatile__(
        "pxor %%mm7, %%mm7\n\t"
        "movq (%4), %%mm6\n"
        "1:\n\t"
        "movq (%0), %%mm0\n\t"
        "movq (%1), %%mm2\n\t"
        "movq %%mm0, %%mm1\n\t"
        "movq %%mm2, %%mm3\n\t"
        "punpcklbw %%mm7, %%mm0\n\t"
        "punpckhbw %%mm7, %%mm1\n\t"
        "punpcklbw %%mm7, %%mm2\n\t"
        "punpckhbw %%mm7, %%mm3\n\t"
        "paddw %%mm1, %%mm0\n\t"
        "paddw %%mm3, %%mm2\n\t"
        "paddw %%mm6, %%mm0\n\t"
        "paddw %%mm2, %%mm0\n\t"
        "psrlw $2, %%mm0\n\t"
        "packuswb %%mm0, %%mm0\n\t"
        "movd %%mm0, (%2)\n\t"
        "add $8, %0\n\t"
        "add $8, %1\n\t"
        "add $4, %2\n\t"
        "decl %3\n\t"
        "jnz 1b\n\t"
        "emms"
        : "+r" (top), "+r" (bottom), "+r" (out), "+r" (width) : "r" (rounding)
        : "memory", "cc", "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)");
}

__attribute__((target("sse2")))
static __m128i average_dword_pairs(const BYTE *top, const BYTE *bottom)
{
    const __m128i a = _mm_loadu_si128((const __m128i *)top), b = _mm_loadu_si128((const __m128i *)bottom);
    const __m128i zero = _mm_setzero_si128();
    const __m128i low = _mm_add_epi16(_mm_unpacklo_epi8(a, zero), _mm_unpacklo_epi8(b, zero));
    const __m128i high = _mm_add_epi16(_mm_unpackhi_epi8(a, zero), _mm_unpackhi_epi8(b, zero));
    const __m128i sum = _mm_add_epi16(_mm_unpacklo_epi64(low, high), _mm_unpackhi_epi64(low, high));

    return _mm_srli_epi16(_mm_add_epi16(sum, _mm_set1_epi16(2)), 2);
}

__attribute__((target("sse2")))
static void average_dword_row_sse2(const BYTE *top, const BYTE *bottom, unsigned int right, BYTE *out, unsigned int width)
{
    for (; right && width >= 4; width -= 4, top += 32, bottom += 32, out += 16)
        _mm_storeu_si128((__m128i *)out, _mm_packus_epi16(average_dword_pairs(top, bottom),
                average_dword_pairs(top + 16, bottom + 16)));
    average_dword_row(top, bottom, right, out, width);
}
#endif

static average_row_func average_row_select(void)
{
#ifdef XDDM_SIMD_VERSIONS
    if (IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE))
        return average_dword_row_sse2;
    if (IsProcessorFeaturePresent(PF_MMX_INSTRUCTIONS_AVAILABLE))
        return average_dword_row_mmx;
#endif
    return average_dword_row;
}

static void average_pixel(enum mipmap_kind kind, const struct mipmap_field *fields, unsigned int count,
        const BYTE *const *samples, BYTE *out, unsigned int size)
{
    DWORD pixels[8], pixel = 0, sum;
    unsigned int i, j;
    float value;

    switch (kind)
    {
        case MIPMAP_BYTES:
            for (i = 0; i < size; ++i)
            {
                for (j = 0, sum = 4; j < 8; ++j)
                    sum += samples[j][i];
                out[i] = sum / 8;
            }
            break;

        case MIPMAP_WORDS:
            for (i = 0; i < size / sizeof(WORD); ++i)
            {
                for (j = 0, sum = 4; j < 8; ++j)
                    sum += ((const WORD *)samples[j])[i];
                ((WORD *)out)[i] = sum / 8;
            }
            break;

        case MIPMAP_HALVES:
            for (i = 0; i < size / sizeof(WORD); ++i)
            {
                for (j = 0, value = 0.0f; j < 8; ++j)
                    value += float_16_to_32((const WORD *)samples[j] + i);
                value /= 8.0f;
                ((WORD *)out)[i] = float_32_to_16(&value);
            }
            break;

        case MIPMAP_FLOATS:
            for (i = 0; i < size / sizeof(float); ++i)
            {
                for (j = 0, value = 0.0f; j < 8; ++j)
                    value += ((const float *)samples[j])[i] / 8.0f;
                ((float *)out)[i] = value;
            }
            break;

        case MIPMAP_FIELDS:
            memset(pixels, 0, sizeof(pixels));
            for (j = 0; j < 8; ++j)
                memcpy(&pixels[j], samples[j], size);
            for (i = 0; i < count; ++i)
            {
                for (j = 0, sum = 4; j < 8; ++j)
                    sum += pixels[j] >> fields[i].offset & fields[i].mask;
                pixel |= sum / 8 << fields[i].offset;
            }
            memcpy(out, &pixel, size);
            break;

        case MIPMAP_UNSUPPORTED:
            break;
    }
}

BOOL xddm_mipmap_supported(const struct wined3d_format *format)
{
    return mipmap_kind(format) != MIPMAP_UNSUPPORTED;
}

void xddm_mipmap_shrink(const struct wined3d_format *format, const struct xddm_mipmap_level *from,
        const struct xddm_mipmap_level *to)
{
    const unsigned int size = format->byte_count, right = from->width > 1 ? size : 0;
    const average_row_func average_row = average_row_select();
    const enum mipmap_kind kind = mipmap_kind(format);
    unsigned int x, y, z, i, count = 0;
    const BYTE *rows[4], *samples[8];
    struct mipmap_field fields[4];
    BYTE *out;

    assert(kind != MIPMAP_UNSUPPORTED);
    assert(to->width == max(from->width / 2, 1));
    assert(to->height == max(from->height / 2, 1));
    assert(to->depth == max(from->depth / 2, 1));

    if (kind == MIPMAP_FIELDS)
        count = mipmap_fields(format, fields);
    for (z = 0; z < to->depth; ++z)
    {
        for (y = 0; y < to->height; ++y)
        {
            rows[0] = from->data + 2 * z * from->slice_pitch + 2 * y * from->row_pitch;
            rows[1] = rows[0] + (from->height > 1 ? from->row_pitch : 0);
            rows[2] = rows[0] + (from->depth > 1 ? from->slice_pitch : 0);
            rows[3] = rows[1] + (from->depth > 1 ? from->slice_pitch : 0);
            out = to->data + z * to->slice_pitch + y * to->row_pitch;
            if (kind == MIPMAP_BYTES && size == sizeof(DWORD) && from->depth == 1)
            {
                average_row(rows[0], rows[1], from->width > 1, out, to->width);
                continue;
            }
            for (x = 0; x < to->width; ++x, out += size)
            {
                for (i = 0; i < 4; ++i)
                {
                    samples[2 * i] = rows[i] + 2 * x * size;
                    samples[2 * i + 1] = samples[2 * i] + right;
                }
                average_pixel(kind, fields, count, samples, out, size);
            }
        }
    }
}
