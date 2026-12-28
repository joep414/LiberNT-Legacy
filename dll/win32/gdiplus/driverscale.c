/*
 * PROJECT:     LiberNT GDI+
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which scaled pictures are offered to the display driver, and how they are placed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gdiplus_private.h"
#include "driverscale.h"

#define RATIO_STEPS 8
#define RATIO_KINDS (2 * RATIO_STEPS + 1)
#define LARGE_PIXELS (128 * 128)

static BYTE pauses[2 * 2 * 2 * RATIO_KINDS];

static INT place_source(INT position, INT src_count, INT dst_count, BOOL half_pixel)
{
    LONGLONG twice = 2 * (LONGLONG)position * dst_count + src_count - (half_pixel ? 0 : dst_count - src_count);
    LONGLONG place = twice / (2 * (LONGLONG)src_count);

    return place - (twice < 0 && twice % (2 * (LONGLONG)src_count) != 0);
}

static INT count_places_up_to(INT target, INT src_count, INT dst_count, BOOL half_pixel)
{
    INT low = 0, high = src_count + 1, middle;

    while (low < high)
    {
        middle = low + (high - low) / 2;
        if (place_source(middle, src_count, dst_count, half_pixel) <= target)
            low = middle + 1;
        else
            high = middle;
    }
    return low;
}

static INT count_lost(INT hidden, INT src_count, INT dst_count, BOOL opaque)
{
    return opaque && 2 * (LONGLONG)hidden * src_count >= dst_count ? 2 : 1;
}

BOOL driver_scale_axis(INT src_start, INT src_count, INT dst_start, INT dst_count, INT first, INT last,
    BOOL half_pixel, BOOL opaque, struct driver_axis *axis)
{
    INT from = 0, to = src_count, begin = 0, end = dst_count;

    axis->core_start = axis->clip_start = first;
    axis->core_end = axis->clip_end = last;
    if (dst_count > src_count)
    {
        if (opaque)
        {
            INT faded = half_pixel ? (dst_count + src_count - 1) / (2 * src_count) : 0;
            INT solid = half_pixel ? dst_count - faded : (src_count - 1) * (LONGLONG)dst_count / src_count + 1;

            axis->clip_start = max(first, dst_start + faded);
            axis->clip_end = min(last, dst_start + solid);
            if (axis->clip_start >= axis->clip_end)
                return FALSE;
        }
        from = count_places_up_to(axis->clip_start - dst_start, src_count, dst_count, half_pixel) - 1;
        to = count_places_up_to(axis->clip_end - dst_start - 1, src_count, dst_count, half_pixel);
        from = max(opaque ? from : from - 1, 0);
        to = min(opaque ? to : to + 1, src_count);
        begin = place_source(from, src_count, dst_count, half_pixel);
        end = place_source(to, src_count, dst_count, half_pixel);
        axis->core_start = max(axis->clip_start, dst_start + place_source(
            min(from + count_lost(axis->clip_start - dst_start - begin, src_count, dst_count, opaque), to),
            src_count, dst_count, half_pixel));
        axis->core_end = min(axis->clip_end, dst_start + place_source(
            max(to - count_lost(dst_start + end - axis->clip_end, src_count, dst_count, opaque), from),
            src_count, dst_count, half_pixel));
        if (!opaque)
        {
            axis->clip_start = axis->core_start;
            axis->clip_end = axis->core_end;
        }
    }
    axis->src_start = src_start + from;
    axis->src_count = to - from;
    axis->dst_start = dst_start + begin;
    axis->dst_count = end - begin;
    return axis->core_start < axis->core_end &&
           axis->core_start - first + last - axis->core_end <= (last - first) / 4;
}

static UINT add_edges(const RECT *outer, const RECT *inner, BOOL solid, struct driver_edge *edges)
{
    const RECT around[] =
    {
        {outer->left, outer->top, outer->right, inner->top},
        {outer->left, inner->top, inner->left, inner->bottom},
        {inner->right, inner->top, outer->right, inner->bottom},
        {outer->left, inner->bottom, outer->right, outer->bottom}
    };
    UINT i, count = 0;

    for (i = 0; i < ARRAYSIZE(around); i++)
    {
        if (around[i].left >= around[i].right || around[i].top >= around[i].bottom)
            continue;
        edges[count].area = around[i];
        edges[count++].solid = solid;
    }
    return count;
}

UINT driver_scale_edges(const RECT *area, const RECT *solid, const RECT *core, struct driver_edge *edges)
{
    UINT count = add_edges(area, solid, FALSE, edges);

    return count + add_edges(solid, core, TRUE, edges + count);
}

UINT driver_scale_kind(BOOL screen, BOOL blend, INT src_width, INT src_height,
    INT dst_width, INT dst_height, INT visible_width, INT visible_height)
{
    DOUBLE ratio = ((DOUBLE)dst_width * dst_height) / ((DOUBLE)src_width * src_height);
    BOOL large = (LONGLONG)visible_width * visible_height >= LARGE_PIXELS;
    INT step = 0;

    for (; ratio >= 2.0 && step < RATIO_STEPS; step += 2)
        ratio /= 2.0;
    for (; ratio < 1.0 && step > -RATIO_STEPS; step -= 2)
        ratio *= 2.0;
    if (ratio >= 1.4142135623730951 && step < RATIO_STEPS)
        step++;
    return (((screen ? 1 : 0) * 2 + (blend ? 1 : 0)) * 2 + (large ? 1 : 0)) * RATIO_KINDS + step + RATIO_STEPS;
}

BOOL driver_scale_smoothed(const ARGB *row, INT count)
{
    INT i;

    for (i = 0; i < count; i++)
        if ((row[i] & 0xFF) > 0x20 && (row[i] & 0xFF) < 0xD0)
            return TRUE;
    return FALSE;
}

BOOL driver_scale_wanted(UINT kind)
{
    BYTE pause = pauses[kind];

    if (!pause)
        return TRUE;
    pauses[kind] = pause - 1;
    return FALSE;
}

void driver_scale_done(UINT kind, BOOL accepted)
{
    pauses[kind] = accepted ? 0 : DRIVER_SCALE_PAUSE;
}
