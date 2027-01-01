/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel services of an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "xddm_stream.h"

#define XDDM_MAX_SURFACE_ID 0xffff
#define XDDM_MAX_SURFACES 128

struct xddm_format
{
    DWORD format;
    DWORD operations;
    WORD flip_samples, blt_samples;
    DDPIXELFORMAT pixel_format;
};

struct xddm_info
{
    unsigned int level;
    BOOL usable;
    BOOL nonlocal;
    D3DCAPS9 caps;
    DWORD caps1, caps2, colour_key_caps, fx_caps, surface_caps;
    DWORD width, height;
    DWORD display_format;
    DWORD max_vertex_count;
    struct xddm_format *formats;
    unsigned int format_count;
    DWORD *queries;
    unsigned int query_count;
};

struct xddm_device
{
    LONG refcount;
    HANDLE object;
    CRITICAL_SECTION lock;
    struct xddm_resource *flipped;
    struct xddm_info info;
    DWORD mode;
    DWORD first_free_id;
    DWORD ids[(XDDM_MAX_SURFACE_ID + 1) / 32];
};

struct xddm_resource_desc
{
    DWORD caps, caps2;
    DWORD width, height, depth;
    unsigned int levels, layers, buffers;
    DWORD samples;
    const struct xddm_format *format;
};

struct xddm_surface
{
    HANDLE handle;
    DWORD id;
    DWORD width, height, depth;
    LONG pitch, slice_pitch;
    BOOL locked;
};

struct xddm_resource
{
    struct xddm_device *device;
    struct xddm_resource_desc desc;
    struct xddm_format format;
    DWORD caps;
    unsigned int count, shown;
    struct xddm_surface surfaces[1];
};

struct xddm_mapping
{
    void *data;
    LONG pitch, slice_pitch;
};

struct xddm_buffer
{
    struct xddm_device *device;
    HANDLE handle;
    DWORD id, size;
    void *memory;
};

typedef void (*xddm_response)(void *owner, DWORD query, const void *data, DWORD size);

struct xddm_context
{
    struct xddm_device *device;
    xddm_response response;
    void *response_owner;
    ULONG_PTR handle;
    HANDLE command_buffer;
    BYTE *commands;
    DWORD command_capacity;
    HANDLE index_buffer;
    WORD *indices;
    DWORD index_capacity, index_id;
};

struct xddm_device *xddm_device_create(HDC dc);
void xddm_device_incref(struct xddm_device *device);
void xddm_device_decref(struct xddm_device *device);
HRESULT xddm_device_restore(struct xddm_device *device, BOOL *new_mode);
HRESULT xddm_device_set_exclusive(struct xddm_device *device, BOOL exclusive);
BOOL xddm_device_memory(struct xddm_device *device, DWORD caps, DWORD *total, DWORD *available);
HRESULT xddm_device_wait_vertical_blank(struct xddm_device *device);
void xddm_device_show_desktop(struct xddm_device *device);
const struct xddm_format *xddm_device_format(const struct xddm_device *device, DWORD format);
DWORD xddm_device_allocate_id(struct xddm_device *device);
void xddm_device_free_id(struct xddm_device *device, DWORD id);

DWORD xddm_format_from_pixel_format(const DDPIXELFORMAT *format);
void xddm_format_to_pixel_format(DWORD format, DDPIXELFORMAT *pixel_format);

HRESULT xddm_resource_create(struct xddm_device *device, const struct xddm_resource_desc *desc,
        struct xddm_resource **resource);
HRESULT xddm_resource_restore(struct xddm_resource *resource);
void xddm_resource_destroy(struct xddm_resource *resource);
BOOL xddm_resource_lost(const struct xddm_resource *resource);
HRESULT xddm_resource_lock(struct xddm_resource *resource, unsigned int index, const RECT *rect, DWORD flags,
        struct xddm_mapping *mapping);
HRESULT xddm_resource_unlock(struct xddm_resource *resource, unsigned int index);
HRESULT xddm_resource_colour_key(struct xddm_resource *resource, const DWORD *colour_key);
HRESULT xddm_resource_fill(struct xddm_resource *resource, unsigned int index, const RECT *rect, DWORD value);
HRESULT xddm_resource_copy(struct xddm_resource *dst, unsigned int dst_index, const RECT *dst_rect,
        struct xddm_resource *src, unsigned int src_index, const RECT *src_rect, const DWORD *colour_key);
HRESULT xddm_resource_flip(struct xddm_resource *resource, unsigned int target, DWORD flags);

HRESULT xddm_buffer_create(struct xddm_device *device, BOOL indices, DWORD hints, DWORD size,
        struct xddm_buffer **buffer);
void xddm_buffer_destroy(struct xddm_buffer *buffer);
HRESULT xddm_buffer_lock(struct xddm_buffer *buffer, DWORD flags, void **memory);
void xddm_buffer_unlock(struct xddm_buffer *buffer);

HRESULT xddm_context_create(struct xddm_device *device, DWORD version, const struct xddm_surface *colour,
        const struct xddm_surface *depth, DWORD command_capacity, DWORD index_capacity,
        struct xddm_context **context);
void xddm_context_destroy(struct xddm_context *context);
HRESULT xddm_context_submit(void *context, const struct xddm_batch *batch, DWORD *error_offset);
