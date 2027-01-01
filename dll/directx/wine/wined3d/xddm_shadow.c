/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Copies of vertex and index buffers in the memory of an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define COBJMACROS
#define DIRECT3D_VERSION 0x0900
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <objbase.h>
#include <d3d9types.h>
#include <d3d9caps.h>
#include <ddraw.h>
#include <ddrawi.h>

#include "xddm_shadow.h"

HRESULT xddm_shadow_create(struct xddm_device *device, BOOL indices, DWORD hints, DWORD size,
        struct xddm_shadow **out)
{
    struct xddm_shadow *shadow;
    HRESULT hr;

    *out = NULL;
    if (!(shadow = calloc(1, indices ? offsetof(struct xddm_shadow, scans[XDDM_INDEX_SCANS]) : sizeof(*shadow))))
        return DDERR_OUTOFMEMORY;
    if (FAILED(hr = xddm_buffer_create(device, indices, hints, size, &shadow->storage)))
    {
        free(shadow);
        return hr;
    }
    shadow->size = size;
    shadow->scan_count = indices ? XDDM_INDEX_SCANS : 0;
    shadow->range_count = 1;
    shadow->ranges[0].end = size;
    *out = shadow;
    return DD_OK;
}

void xddm_shadow_destroy(struct xddm_shadow *shadow)
{
    xddm_buffer_destroy(shadow->storage);
    free(shadow);
}

static BOOL shadow_is_stale(const struct xddm_shadow *shadow)
{
    return shadow->range_count == 1 && !shadow->ranges[0].start && shadow->ranges[0].end == shadow->size;
}

static void shadow_add_range(struct xddm_shadow *shadow, DWORD start, DWORD end)
{
    struct xddm_dirty_range *range;
    unsigned int i = 0;

    while (i < shadow->range_count)
    {
        range = &shadow->ranges[i];
        if (shadow->range_count < XDDM_DIRTY_RANGES && (start > range->end || end < range->start))
        {
            ++i;
            continue;
        }
        start = min(start, range->start);
        end = max(end, range->end);
        *range = shadow->ranges[--shadow->range_count];
    }
    shadow->ranges[shadow->range_count].start = start;
    shadow->ranges[shadow->range_count++].end = end;
}

void xddm_shadow_change(struct xddm_shadow *shadow, DWORD offset, DWORD size, BOOL append)
{
    if (!size)
        size = shadow->size;
    if (offset >= shadow->size)
        return;
    memset(shadow->scans, 0, shadow->scan_count * sizeof(*shadow->scans));
    shadow->draws = 0;
    if (!append)
    {
        shadow->overwritten = TRUE;
        shadow->rewrites += shadow->used;
    }
    shadow_add_range(shadow, offset, offset + min(size, shadow->size - offset));
}

BOOL xddm_shadow_dirty(const struct xddm_shadow *shadow, DWORD start, DWORD end)
{
    unsigned int i;

    for (i = 0; i < shadow->range_count; ++i)
    {
        if (start < shadow->ranges[i].end && end > shadow->ranges[i].start)
            return TRUE;
    }
    return FALSE;
}

BOOL xddm_shadow_replaces(const struct xddm_shadow *shadow)
{
    return shadow->used && (shadow->overwritten || shadow_is_stale(shadow));
}

BOOL xddm_shadow_settled(const struct xddm_shadow *shadow, BOOL dynamic)
{
    return !dynamic && shadow->rewrites < XDDM_REWRITES;
}

BOOL xddm_shadow_worthwhile(struct xddm_shadow *shadow, BOOL dynamic, DWORD start, DWORD end, DWORD count)
{
    if (!xddm_shadow_dirty(shadow, start, end) || xddm_shadow_settled(shadow, dynamic)
            || ++shadow->draws > XDDM_REPEATED_DRAWS)
        return TRUE;
    return count >= XDDM_SMALL_DRAW && (!shadow->overwritten || shadow_is_stale(shadow));
}

HRESULT xddm_shadow_load(struct xddm_shadow *shadow, const void *data, DWORD start, DWORD end)
{
    struct xddm_dirty_range *range, copy;
    DWORD flags = DDLOCK_NOOVERWRITE;
    unsigned int i = 0;
    void *memory;
    HRESULT hr;

    if (!xddm_shadow_dirty(shadow, start, end))
        return DD_OK;
    if (shadow->used && shadow_is_stale(shadow))
        flags = DDLOCK_DISCARDCONTENTS;
    else if (shadow->used && shadow->overwritten)
        flags = 0;
    if (FAILED(hr = xddm_buffer_lock(shadow->storage, flags, &memory)))
        return hr;

    while (i < shadow->range_count)
    {
        range = &shadow->ranges[i];
        if (start >= range->end || end <= range->start)
        {
            ++i;
            continue;
        }
        copy.start = max(start, range->start);
        copy.end = min(end, range->end);
        if (copy.start > range->start && copy.end < range->end)
        {
            if (shadow->range_count < XDDM_DIRTY_RANGES)
            {
                shadow->ranges[shadow->range_count].start = copy.end;
                shadow->ranges[shadow->range_count++].end = range->end;
                range->end = copy.start;
            }
            else
            {
                copy = *range;
                *range = shadow->ranges[--shadow->range_count];
            }
        }
        else if (copy.start > range->start)
            range->end = copy.start;
        else if (copy.end < range->end)
            range->start = copy.end;
        else
            *range = shadow->ranges[--shadow->range_count];
        memcpy((BYTE *)memory + copy.start, (const BYTE *)data + copy.start, copy.end - copy.start);
    }
    xddm_buffer_unlock(shadow->storage);
    if (flags || !shadow->range_count)
        shadow->overwritten = FALSE;
    shadow->used = TRUE;
    return DD_OK;
}

void xddm_scan_indices(const void *indices, DWORD index_size, DWORD count, DWORD *low, DWORD *high)
{
    const DWORD *dwords = indices;
    const WORD *words = indices;
    DWORD i, index;

    *low = ~0u;
    *high = 0;
    for (i = 0; i < count; ++i)
    {
        index = index_size == sizeof(WORD) ? words[i] : dwords[i];
        *low = min(*low, index);
        *high = max(*high, index);
    }
}

void xddm_shadow_scan(struct xddm_shadow *shadow, const void *data, DWORD index_size, DWORD start, DWORD count,
        DWORD *low, DWORD *high)
{
    struct xddm_index_scan *scan;

    assert(shadow->scan_count && count);
    scan = &shadow->scans[(start ^ (start / XDDM_INDEX_SCANS) ^ count) % XDDM_INDEX_SCANS];
    if (scan->start != start || scan->count != count || scan->size != index_size)
    {
        scan->start = start;
        scan->count = count;
        scan->size = index_size;
        xddm_scan_indices((const BYTE *)data + (SIZE_T)start * index_size, index_size, count, &scan->low, &scan->high);
    }
    *low = scan->low;
    *high = scan->high;
}
