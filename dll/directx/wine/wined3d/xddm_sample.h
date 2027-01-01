/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex textures read on the processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "wined3d_private.h"
#include "xddm_mipmap.h"

#define XDDM_SAMPLE_FACES 6
#define XDDM_SAMPLE_LEVELS 16

struct xddm_sample_texture
{
    const struct wined3d_format *format;
    struct wined3d_sampler_desc desc;
    unsigned int face_count, level_count;
    struct xddm_mipmap_level levels[XDDM_SAMPLE_FACES][XDDM_SAMPLE_LEVELS];
};

BOOL xddm_sample_supported(const struct wined3d_format *format);
void xddm_sample(const struct xddm_sample_texture *texture, const float *coordinates, float *out);
