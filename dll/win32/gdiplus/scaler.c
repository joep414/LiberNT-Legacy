/*
 * PROJECT:     LiberNT GDI+
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scaling of upright pictures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "objbase.h"
#include "gdiplus.h"
#include "scaler.h"

#if defined(_M_IX86) || defined(_M_AMD64)
#include <emmintrin.h>
#define SCALE_HAVE_SSE2
#if defined(__GNUC__) || defined(__clang__)
#define SCALE_SSE2 __attribute__((target("sse2")))
#else
#define SCALE_SSE2
#endif
#endif

#define INTEGER_WEIGHT_BITS 8
#define SSE2_WEIGHT_BITS 14
#define SSE2_EXTRA_BITS 6

enum scale_filter
{
    FILTER_TENT,
    FILTER_CUBIC,
    FILTER_WIDE_TENT,
    FILTER_WIDE_CUBIC,
    FILTER_AREA
};

struct scale_table
{
    INT *first;
    SHORT *weights;
    INT taps;
    INT stride;
    INT start;
    INT end;
};

struct scale_loops
{
    INT weight_bits;
    INT pixel_size;
    void (*scale_row)(const ARGB *source, void *row, const struct scale_table *table, INT width);
    void (*blend_rows)(const void *const *rows, const SHORT *weights, INT taps, ARGB *target, INT width);
};

static DOUBLE cubic(DOUBLE a, DOUBLE x)
{
    x = fabs(x);
    if (x < 1.0)
        return ((a + 2.0) * x - (a + 3.0)) * x * x + 1.0;
    if (x < 2.0)
        return (((x - 5.0) * x + 8.0) * x - 4.0) * a;
    return 0.0;
}

static DOUBLE sharp_cubic_integral(DOUBLE x)
{
    DOUBLE t = fabs(x), sum;

    if (t < 1.0)
        sum = ((t / 4.0 - 2.0 / 3.0) * t * t + 1.0) * t;
    else if (t < 2.0)
        sum = (((-t / 4.0 + 5.0 / 3.0) * t - 4.0) * t + 4.0) * t - 5.0 / 6.0;
    else
        sum = 0.5;
    return x < 0.0 ? -sum : sum;
}

static DOUBLE tent_integral(DOUBLE x)
{
    DOUBLE t = min(fabs(x), 1.0), sum = t - t * t / 2.0;

    return x < 0.0 ? -sum : sum;
}

static enum scale_filter get_filter(InterpolationMode mode, enum scale_tier tier, DOUBLE step)
{
    switch (mode)
    {
    case InterpolationModeBicubic:
        return tier == SCALE_TIER_SSE2 ? FILTER_CUBIC : FILTER_TENT;
    case InterpolationModeHighQualityBilinear:
        if (tier == SCALE_TIER_SSE2) return FILTER_WIDE_TENT;
        return step > 1.0 ? FILTER_AREA : FILTER_TENT;
    case InterpolationModeHighQuality:
    case InterpolationModeHighQualityBicubic:
        if (tier == SCALE_TIER_SSE2) return FILTER_WIDE_CUBIC;
        return step > 1.0 ? FILTER_AREA : FILTER_TENT;
    default:
        return FILTER_TENT;
    }
}

static DOUBLE get_reach(enum scale_filter filter, DOUBLE step)
{
    switch (filter)
    {
    case FILTER_CUBIC:
        return 2.0;
    case FILTER_WIDE_TENT:
        return max(step, 1.0) + 0.5;
    case FILTER_WIDE_CUBIC:
        return 2.0 * max(step, 1.0) + 0.5;
    case FILTER_AREA:
        return step / 2.0 + 0.5;
    default:
        return 1.0;
    }
}

static DOUBLE get_weight(enum scale_filter filter, DOUBLE step, DOUBLE distance)
{
    DOUBLE shrink = max(step, 1.0);

    switch (filter)
    {
    case FILTER_CUBIC:
        return cubic(-0.5, distance);
    case FILTER_WIDE_TENT:
        return tent_integral((distance + 0.5) / shrink) - tent_integral((distance - 0.5) / shrink);
    case FILTER_WIDE_CUBIC:
        return sharp_cubic_integral((distance + 0.5) / shrink) - sharp_cubic_integral((distance - 0.5) / shrink);
    case FILTER_AREA:
        return max(min(distance + 0.5, step / 2.0) - max(distance - 0.5, -step / 2.0), 0.0);
    default:
        return max(1.0 - fabs(distance), 0.0);
    }
}

static BOOL get_window(const struct scale_axis *axis, BOOL flip, DOUBLE reach, INT index,
    DOUBLE *center, INT *left, INT *right)
{
    *center = axis->center + index * axis->step;
    if (flip)
        *center = fmod(*center, 2.0 * axis->src_size);
    *left = *right = 0;
    if (*center + reach <= 0.0 && !flip)
        return FALSE;
    if (*center - reach >= axis->src_size - 1.0 && !flip)
    {
        *left = *right = axis->src_size - 1;
        return FALSE;
    }
    *left = (INT)floor(*center - reach) + 1;
    *right = (INT)ceil(*center + reach) - 1;
    return TRUE;
}

static INT fold(INT position, INT size, BOOL flip)
{
    if (!flip)
        return position;
    position %= 2 * size;
    if (position < 0) position += 2 * size;
    return position < size ? position : 2 * size - 1 - position;
}

static void free_table(struct scale_table *table)
{
    free(table->first);
    free(table->weights);
}

static GpStatus init_table(struct scale_table *table, const struct scale_axis *axis,
    InterpolationMode mode, BOOL flip, enum scale_tier tier, INT weight_bits)
{
    enum scale_filter filter = get_filter(mode, tier, axis->step);
    DOUBLE reach = get_reach(filter, axis->step), center, sum, total;
    INT i, j, left, right, position, before, now;
    SHORT *weights;

    table->taps = 1;
    for (i = 0; i < axis->dst_count && table->taps < 2.0 * reach; i++)
        if (get_window(axis, flip, reach, i, &center, &left, &right))
            table->taps = max(table->taps, right - left + 1);
    table->taps = min(table->taps, axis->src_size);
    table->stride = (table->taps + 1) & ~1;
    if (axis->dst_count > INT_MAX / (INT)sizeof(SHORT) / table->stride)
        return OutOfMemory;

    table->first = malloc(axis->dst_count * sizeof(INT));
    table->weights = malloc(axis->dst_count * table->stride * sizeof(SHORT));
    if (!table->first || !table->weights)
        return OutOfMemory;
    memset(table->weights, 0, axis->dst_count * table->stride * sizeof(SHORT));

    table->start = axis->src_size;
    table->end = 0;
    for (i = 0; i < axis->dst_count; i++)
    {
        BOOL inside = get_window(axis, flip, reach, i, &center, &left, &right);

        position = axis->src_size - table->taps;
        for (j = left; j <= right; j++)
            position = min(position, max(fold(j, axis->src_size, flip), 0));
        table->first[i] = position;
        table->start = min(table->start, position);
        table->end = max(table->end, position + table->taps);
        if (!inside)
            continue;

        weights = table->weights + i * table->stride;
        if (filter == FILTER_TENT && !flip)
        {
            now = (INT)floor((1.0 - (center - left)) * (1 << weight_bits) + 0.5);
            if (left >= 0)
                weights[left - position] = now;
            if (right > left && right < axis->src_size)
                weights[right - position] = (1 << weight_bits) - now;
            continue;
        }

        sum = 0.0;
        for (j = left; j <= right; j++)
            sum += get_weight(filter, axis->step, j - center);
        total = 0.0;
        before = 0;
        for (j = left; j <= right; j++)
        {
            total += get_weight(filter, axis->step, j - center);
            now = (INT)floor(total / sum * (1 << weight_bits) + 0.5);
            position = fold(j, axis->src_size, flip);
            if (position >= 0 && position < axis->src_size)
                weights[position - table->first[i]] += now - before;
            before = now;
        }
    }
    return Ok;
}

static void premultiply_row(ARGB *pixels, INT width)
{
    INT i;

    for (i = 0; i < width; i++)
    {
        DWORD alpha = pixels[i] >> 24, rb, g;

        if (alpha == 0xff)
            continue;
        rb = (pixels[i] & 0x00ff00ff) * alpha + 0x00800080;
        rb = ((rb + ((rb >> 8) & 0x00ff00ff)) >> 8) & 0x00ff00ff;
        g = ((pixels[i] >> 8) & 0xff) * alpha + 0x80;
        g = (g + (g >> 8)) & 0xff00;
        pixels[i] = alpha << 24 | rb | g;
    }
}

static void scale_row_integer(const ARGB *source, void *row, const struct scale_table *table, INT width)
{
    const SHORT *weights = table->weights;
    ARGB *target = row;
    INT i, j;

    for (i = 0; i < width; i++, weights += table->stride)
    {
        const ARGB *pixels = source + table->first[i] - table->start;
        DWORD rb = 0x00800080, ag = 0x00800080;

        for (j = 0; j < table->taps; j++)
        {
            rb += (pixels[j] & 0x00ff00ff) * weights[j];
            ag += ((pixels[j] >> 8) & 0x00ff00ff) * weights[j];
        }
        target[i] = ((rb >> 8) & 0x00ff00ff) | (ag & 0xff00ff00);
    }
}

static void blend_rows_integer(const void *const *rows, const SHORT *weights, INT taps, ARGB *target, INT width)
{
    INT i, j;

    if (taps == 1 && weights[0] == 1 << INTEGER_WEIGHT_BITS)
    {
        memcpy(target, rows[0], width * sizeof(ARGB));
        return;
    }
    for (i = 0; i < width; i++)
    {
        DWORD rb = 0x00800080, ag = 0x00800080;

        for (j = 0; j < taps; j++)
        {
            ARGB pixel = ((const ARGB *)rows[j])[i];

            rb += (pixel & 0x00ff00ff) * weights[j];
            ag += ((pixel >> 8) & 0x00ff00ff) * weights[j];
        }
        target[i] = ((rb >> 8) & 0x00ff00ff) | (ag & 0xff00ff00);
    }
}

static const struct scale_loops integer_loops =
{
    INTEGER_WEIGHT_BITS, sizeof(ARGB), scale_row_integer, blend_rows_integer
};

#ifdef SCALE_HAVE_SSE2

static SCALE_SSE2 __m128i load_weights(const SHORT *weights)
{
    return _mm_set1_epi32((WORD)weights[0] | (DWORD)(WORD)weights[1] << 16);
}

static SCALE_SSE2 void scale_row_sse2(const ARGB *source, void *row, const struct scale_table *table, INT width)
{
    const int shift = SSE2_WEIGHT_BITS - SSE2_EXTRA_BITS;
    const __m128i zero = _mm_setzero_si128(), half = _mm_set1_epi32(1 << (shift - 1));
    const SHORT *weights = table->weights;
    BYTE *target = row;
    INT i, j;

    for (i = 0; i < width; i++, weights += table->stride, target += 8)
    {
        const ARGB *pixels = source + table->first[i] - table->start;
        __m128i sum = half, pair;

        for (j = 0; j + 1 < table->taps; j += 2)
        {
            pair = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)(pixels + j)), zero);
            pair = _mm_unpacklo_epi16(pair, _mm_srli_si128(pair, 8));
            sum = _mm_add_epi32(sum, _mm_madd_epi16(pair, load_weights(weights + j)));
        }
        if (j < table->taps)
        {
            pair = _mm_unpacklo_epi8(_mm_cvtsi32_si128(pixels[j]), zero);
            pair = _mm_unpacklo_epi16(pair, zero);
            sum = _mm_add_epi32(sum, _mm_madd_epi16(pair, load_weights(weights + j)));
        }
        sum = _mm_srai_epi32(sum, shift);
        _mm_storel_epi64((__m128i *)target, _mm_packs_epi32(sum, sum));
    }
}

static SCALE_SSE2 void blend_rows_sse2(const void *const *rows, const SHORT *weights, INT taps, ARGB *target, INT width)
{
    const int shift = SSE2_WEIGHT_BITS + SSE2_EXTRA_BITS;
    const __m128i zero = _mm_setzero_si128(), half = _mm_set1_epi32(1 << (shift - 1)), most = _mm_set1_epi16(255);
    INT i, j;

    for (i = 0; i < width; i += 2)
    {
        BOOL single = i == width - 1;
        __m128i low = half, high = half, one, two, factors;

        for (j = 0; j < taps; j += 2)
        {
            const __m128i *first = (const __m128i *)((const BYTE *)rows[j] + i * 8);
            const __m128i *second = j + 1 < taps ? (const __m128i *)((const BYTE *)rows[j + 1] + i * 8) : NULL;

            one = single ? _mm_loadl_epi64(first) : _mm_loadu_si128(first);
            two = !second ? zero : single ? _mm_loadl_epi64(second) : _mm_loadu_si128(second);
            factors = load_weights(weights + j);
            low = _mm_add_epi32(low, _mm_madd_epi16(_mm_unpacklo_epi16(one, two), factors));
            high = _mm_add_epi32(high, _mm_madd_epi16(_mm_unpackhi_epi16(one, two), factors));
        }
        one = _mm_packs_epi32(_mm_srai_epi32(low, shift), _mm_srai_epi32(high, shift));
        one = _mm_min_epi16(_mm_max_epi16(one, zero), most);
        two = _mm_shufflehi_epi16(_mm_shufflelo_epi16(one, _MM_SHUFFLE(3, 3, 3, 3)), _MM_SHUFFLE(3, 3, 3, 3));
        one = _mm_min_epi16(one, two);
        one = _mm_packus_epi16(one, one);
        if (single)
            target[i] = _mm_cvtsi128_si32(one);
        else
            _mm_storel_epi64((__m128i *)(target + i), one);
    }
}

static const struct scale_loops sse2_loops =
{
    SSE2_WEIGHT_BITS, 4 * sizeof(SHORT), scale_row_sse2, blend_rows_sse2
};

#endif

static BOOL is_axis_valid(const struct scale_axis *axis)
{
    return axis->step > 0.0 && axis->step <= SCALE_MAX_SHRINK && isfinite(axis->center) &&
           axis->dst_count > 0 && axis->src_size > 0 && axis->src_size <= INT_MAX / 4;
}

static BOOL is_axis_unscaled(const struct scale_axis *axis)
{
    return axis->step == 1.0 && axis->center == floor(axis->center);
}

static void *alloc_rows(INT width, INT rows, INT pixel_size)
{
    if (width > INT_MAX / pixel_size / rows)
        return NULL;
    return malloc(width * rows * pixel_size);
}

GpStatus scale_picture(const struct scale_request *request, enum scale_tier tier,
    scale_read read, scale_write write, void *context)
{
    const struct scale_loops *loops;
    InterpolationMode mode = request->mode;
    struct scale_table x = {0}, y = {0};
    INT source_width, source_rows, target_rows, width = request->x.dst_count;
    INT i, row, next = 0, band = 0, band_end = 0;
    ARGB *source = NULL, *target = NULL;
    const void **rows = NULL;
    BYTE *ring = NULL;
    GpStatus status;

#ifdef SCALE_HAVE_SSE2
    if (tier == SCALE_TIER_SSE2)
        loops = &sse2_loops;
    else
#endif
    {
        loops = &integer_loops;
        tier = SCALE_TIER_INTEGER;
    }

    if (request->mode == InterpolationModeNearestNeighbor ||
        !is_axis_valid(&request->x) || !is_axis_valid(&request->y))
        return NotImplemented;
    if (is_axis_unscaled(&request->x) && is_axis_unscaled(&request->y))
        mode = InterpolationModeBilinear;

    status = init_table(&x, &request->x, mode, request->flip, tier, loops->weight_bits);
    if (status == Ok)
        status = init_table(&y, &request->y, mode, request->flip, tier, loops->weight_bits);
    for (i = 1; status == Ok && i < request->y.dst_count; i++)
        if (y.first[i] < y.first[i - 1])
            status = NotImplemented;
    if (status != Ok)
        goto done;

    source_width = x.end - x.start;
    source_rows = min(y.end - y.start, max(SCALE_BAND_ROWS, SCALE_BAND_PIXELS / source_width));
    target_rows = min(request->y.dst_count, max(SCALE_BAND_ROWS, SCALE_BAND_PIXELS / width));
    source = alloc_rows(source_width, source_rows, sizeof(ARGB));
    target = alloc_rows(width, target_rows, sizeof(ARGB));
    ring = alloc_rows(width, y.taps, loops->pixel_size);
    rows = malloc(y.taps * sizeof(*rows));
    if (!source || !target || !ring || !rows)
    {
        status = OutOfMemory;
        goto done;
    }

    for (i = 0; i < request->y.dst_count; i++)
    {
        for (row = max(next, y.first[i]); row < y.first[i] + y.taps; row++)
        {
            ARGB *pixels;

            if (row >= band_end)
            {
                band = row;
                band_end = row + min(y.end - row, source_rows);
                status = read(context, x.start, band, source_width, band_end - band, source);
                if (status != Ok)
                    goto done;
            }
            pixels = source + (row - band) * source_width;
            premultiply_row(pixels, source_width);
            loops->scale_row(pixels, ring + row % y.taps * width * loops->pixel_size, &x, width);
        }
        next = row;
        for (row = 0; row < y.taps; row++)
            rows[row] = ring + (y.first[i] + row) % y.taps * width * loops->pixel_size;
        loops->blend_rows(rows, y.weights + i * y.stride, y.taps, target + i % target_rows * width, width);

        if (i % target_rows == target_rows - 1 || i == request->y.dst_count - 1)
        {
            row = i - i % target_rows;
            status = write(context, row, i - row + 1, target, width * sizeof(ARGB));
            if (status != Ok)
                goto done;
        }
    }

done:
    free_table(&x);
    free_table(&y);
    free(source);
    free(target);
    free(ring);
    free(rows);
    return status;
}
