/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Video memory surfaces driven by an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "libernt/wined3d_xddm.h"

struct ddraw_hal
{
    LONG refcount;
    HANDLE object;
    struct wined3d_device *device;
    struct xddm_device *shared;
    DWORD mode;
    BOOL usable;
    BOOL exclusive;
    DWORD caps;
    DWORD caps2;
    DWORD colour_key_caps;
    DWORD fx_caps;
    DWORD surface_caps;
    DWORD width;
    DWORD height;
    DDPIXELFORMAT format;
    HANDLE gdi;
    HANDLE visible;
};

struct ddraw_hal_surface
{
    struct ddraw_hal *hal;
    struct xddm_storage *chain;
    unsigned int index;
    struct wined3d_texture *texture;
    HANDLE handle;
    DWORD caps;
    DWORD width;
    DWORD height;
    LONG pitch;
    DDPIXELFORMAT format;
    BOOL locked;
    RECT cached;
    HDC dc;
    HANDLE bitmap;
};

struct ddraw_hal *ddraw_hal_create(HDC dc, struct wined3d_device *device);
void ddraw_hal_decref(struct ddraw_hal *hal);
BOOL ddraw_hal_refresh(struct ddraw_hal *hal);
BOOL ddraw_hal_same_format(const DDPIXELFORMAT *a, const DDPIXELFORMAT *b);
BOOL ddraw_hal_supports(const struct ddraw_hal *hal, const DDPIXELFORMAT *format,
        DWORD caps, DWORD caps2, DWORD width, DWORD height);
void ddraw_hal_set_exclusive(struct ddraw_hal *hal, BOOL exclusive);
void ddraw_hal_show_gdi(struct ddraw_hal *hal);
BOOL ddraw_hal_available_memory(struct ddraw_hal *hal, DWORD caps, DWORD *total, DWORD *available);
BOOL ddraw_hal_wait_vertical_blank(struct ddraw_hal *hal, DWORD flags, BOOL *in_vblank);
BOOL ddraw_hal_scan_line(struct ddraw_hal *hal, DWORD *line, HRESULT *result);

HRESULT ddraw_hal_create_surfaces(struct ddraw_hal *hal, const DDPIXELFORMAT *format, DWORD caps,
        DWORD width, DWORD height, unsigned int count, struct ddraw_hal_surface **surfaces);
HRESULT ddraw_hal_restore_surfaces(struct ddraw_hal_surface **surfaces, unsigned int count);
void ddraw_hal_surface_destroy(struct ddraw_hal_surface *surface);
void ddraw_hal_surface_attach(struct ddraw_hal_surface *surface, struct wined3d_texture *texture);
void ddraw_hal_surface_sync(struct ddraw_hal_surface *surface, BOOL write);
BOOL ddraw_hal_surface_lost(const struct ddraw_hal_surface *surface);
HRESULT ddraw_hal_surface_status(const struct ddraw_hal_surface *surface, BOOL flip, DWORD flags);

HRESULT ddraw_hal_surface_lock(struct ddraw_hal_surface *surface, const RECT *rect, DWORD flags, void **data);
HRESULT ddraw_hal_surface_unlock(struct ddraw_hal_surface *surface);
HRESULT ddraw_hal_surface_fill(struct ddraw_hal_surface *surface, const RECT *rect, DWORD colour, BOOL wait);
HRESULT ddraw_hal_surface_copy(struct ddraw_hal_surface *dst, const RECT *dst_rect,
        struct ddraw_hal_surface *src, const RECT *src_rect, const DWORD *colour_key, BOOL wait);
HRESULT ddraw_hal_surface_flip(struct ddraw_hal_surface *current, struct ddraw_hal_surface *target,
        DWORD flags, BOOL wait);

HRESULT ddraw_hal_surface_get_dc(struct ddraw_hal_surface *surface, HDC *dc);
HRESULT ddraw_hal_surface_release_dc(struct ddraw_hal_surface *surface);

BOOL ddraw_hal_surface_is_cached(const struct ddraw_hal_surface *surface, const RECT *rect);
HRESULT ddraw_hal_surface_read(struct ddraw_hal_surface *surface, const RECT *rect, void *system, LONG system_pitch);
HRESULT ddraw_hal_surface_write(struct ddraw_hal_surface *surface, const RECT *rect,
        const void *system, LONG system_pitch, const DWORD *colour_key, BOOL mirrored);
