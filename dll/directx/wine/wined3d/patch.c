/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Curved surface patches
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wined3d_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3d);

void CDECL wined3d_patch_init(struct wined3d_patch *patch, enum wined3d_patch_type type, unsigned int handle,
        const float *segments, const void *info)
{
    memset(patch, 0, sizeof(*patch));
    patch->type = type;
    patch->handle = handle;
    patch->has_segments = !!segments;
    patch->has_info = !!info;
    if (segments)
        memcpy(patch->segments, segments, (type == WINED3D_PATCH_TRI ? 3 : 4) * sizeof(*segments));
    if (info)
        memcpy(&patch->info, info, type == WINED3D_PATCH_TRI ? sizeof(patch->info.tri) : sizeof(patch->info.rect));
}

BOOL CDECL wined3d_patch_vertex_range(const struct wined3d_patch *patch, unsigned int *first, unsigned int *count)
{
    const struct wined3d_rect_patch_info *rect = &patch->info.rect;
    UINT64 start, size;

    *first = *count = 0;
    if (!patch->has_info)
        return TRUE;
    if (patch->type == WINED3D_PATCH_TRI)
    {
        start = patch->info.tri.start_vertex_offset;
        size = patch->info.tri.vertex_count;
    }
    else
    {
        if (!rect->width || !rect->height)
            return FALSE;
        start = (UINT64)rect->start_vertex_offset_height * rect->stride;
        size = (UINT64)(rect->height - 1) * rect->stride;
        if (start > UINT_MAX || size > UINT_MAX)
            return FALSE;
        start += rect->start_vertex_offset_width;
        size += rect->width;
    }
    if (!size || start + size > UINT_MAX)
        return FALSE;
    *first = start;
    *count = size;
    return TRUE;
}

HRESULT CDECL wined3d_device_context_draw_patch(struct wined3d_device_context *context, const struct wined3d_patch *patch)
{
    unsigned int first, count;

    TRACE("context %p, patch %p.\n", context, patch);

    if (!context->device->adapter->adapter_ops->adapter_draw_patch)
    {
        WARN("Patches are not supported.\n");
        return WINED3D_OK;
    }
    if ((!patch->handle && !patch->has_info) || !wined3d_patch_vertex_range(patch, &first, &count))
        return WINED3DERR_INVALIDCALL;
    wined3d_device_context_emit_draw_patch(context, patch);
    return WINED3D_OK;
}

HRESULT CDECL wined3d_device_context_delete_patch(struct wined3d_device_context *context, unsigned int handle)
{
    TRACE("context %p, handle %#x.\n", context, handle);

    if (!context->device->adapter->adapter_ops->adapter_delete_patch || !handle)
        return WINED3DERR_INVALIDCALL;
    wined3d_device_context_emit_delete_patch(context, handle);
    return WINED3D_OK;
}
