/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mipmap generation on the processor for XDDM display drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct wined3d_format;

struct xddm_mipmap_level
{
    BYTE *data;
    unsigned int row_pitch, slice_pitch;
    unsigned int width, height, depth;
};

BOOL xddm_mipmap_supported(const struct wined3d_format *format);
void xddm_mipmap_shrink(const struct wined3d_format *format, const struct xddm_mipmap_level *from,
        const struct xddm_mipmap_level *to);
