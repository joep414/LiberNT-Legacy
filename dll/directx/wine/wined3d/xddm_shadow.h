/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Copies of vertex and index buffers in the memory of an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "wined3d_private.h"
#include "xddm_kernel.h"

#define XDDM_DIRTY_RANGES 16
#define XDDM_INDEX_SCANS 64
#define XDDM_REWRITES 4
#define XDDM_REPEATED_DRAWS 4
#define XDDM_SMALL_DRAW 64

struct xddm_dirty_range
{
    DWORD start, end;
};

struct xddm_index_scan
{
    DWORD start, count, size, low, high;
};

struct xddm_shadow
{
    struct xddm_buffer *storage;
    DWORD size, batch;
    BOOL used, overwritten;
    unsigned int rewrites, draws;
    unsigned int range_count;
    struct xddm_dirty_range ranges[XDDM_DIRTY_RANGES];
    unsigned int scan_count;
    struct xddm_index_scan scans[1];
};

HRESULT xddm_shadow_create(struct xddm_device *device, BOOL indices, DWORD hints, DWORD size,
        struct xddm_shadow **shadow);
void xddm_shadow_destroy(struct xddm_shadow *shadow);
void xddm_shadow_change(struct xddm_shadow *shadow, DWORD offset, DWORD size, BOOL append);
BOOL xddm_shadow_dirty(const struct xddm_shadow *shadow, DWORD start, DWORD end);
BOOL xddm_shadow_replaces(const struct xddm_shadow *shadow);
BOOL xddm_shadow_settled(const struct xddm_shadow *shadow, BOOL dynamic);
BOOL xddm_shadow_worthwhile(struct xddm_shadow *shadow, BOOL dynamic, DWORD start, DWORD end, DWORD count);
HRESULT xddm_shadow_load(struct xddm_shadow *shadow, const void *data, DWORD start, DWORD end);
void xddm_shadow_scan(struct xddm_shadow *shadow, const void *data, DWORD index_size, DWORD start, DWORD count,
        DWORD *low, DWORD *high);
void xddm_scan_indices(const void *indices, DWORD index_size, DWORD count, DWORD *low, DWORD *high);
