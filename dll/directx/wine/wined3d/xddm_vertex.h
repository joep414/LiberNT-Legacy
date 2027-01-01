/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex processing for an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "wined3d_private.h"
#include "xddm_stream.h"
#include "xddm_program.h"

enum xddm_projection
{
    XDDM_PROJECTION_NONE,
    XDDM_PROJECTION_DIVIDE,
    XDDM_PROJECTION_EMIT,
};

#define XDDM_LAYOUT_TOKENS 64

struct xddm_vertex_texture
{
    unsigned int stage, components, divisor;
    enum xddm_projection projection;
    DWORD wrap;
};

struct xddm_vertex_layout
{
    DWORD handle, stride;
    unsigned int count;
    D3DVERTEXELEMENT9 elements[XDDM_PROGRAM_INPUTS];
    BYTE inputs[XDDM_PROGRAM_INPUTS], sizes[XDDM_PROGRAM_INPUTS];
};

struct xddm_vertex_setup
{
    const struct wined3d_ffp_vs_settings *settings;
    const struct wined3d_ffp_vs_constants *constants;
    const struct wined3d_ffp_fog_constants *fog;
    const struct wined3d_stream_info *stream_info;
    enum wined3d_ffp_ps_fog_mode fog_function;
    struct wined3d_viewport viewport;
    float guard_band[4];
    DWORD clip_planes;
    BOOL legacy_lighting, flat, hardware, point_size, shaded_fog;
    const struct xddm_program *program;
    const struct xddm_vertex_layout *layout;
    unsigned int instance;
    const struct wined3d_vec4 *float_constants;
    const struct wined3d_ivec4 *integer_constants;
    const BOOL *boolean_constants;
    const struct xddm_sample_texture *vertex_textures;
    unsigned int texture_count;
    struct xddm_vertex_texture textures[WINED3D_MAX_FFP_TEXTURES];
};

struct xddm_clip_vertex
{
    float position[4];
    float planes[XDDM_CLIP_PLANES];
    DWORD code;
};

struct xddm_vertex_pipe
{
    struct xddm_clip_vertex *clip;
    SIZE_T clip_capacity;
    WORD *indices;
    SIZE_T index_capacity;
    unsigned int *corners;
    SIZE_T corner_capacity;
    struct xddm_program_run run;
};

BOOL xddm_vertex_layout_init(struct xddm_vertex_layout *layout, const struct xddm_program *program,
        const struct wined3d_stream_info *stream_info, DWORD type_caps);
BOOL xddm_vertex_layout_direct(struct xddm_vertex_layout *layout, const struct xddm_program *program,
        const struct wined3d_stream_info *stream_info, const struct wined3d_stream_state *streams, DWORD type_caps,
        BOOL point_size);
unsigned int xddm_vertex_layout_tokens(const struct xddm_vertex_layout *layout, DWORD *tokens, unsigned int capacity);
typedef HRESULT (*xddm_vertex_draw_func)(struct xddm_vertex_pipe *pipe, const struct xddm_vertex_setup *setup,
        struct xddm_stream *stream, enum xddm_primitive primitive, unsigned int start, unsigned int count,
        const void *indices, unsigned int index_size, int base_vertex);
HRESULT xddm_vertex_draw(struct xddm_vertex_pipe *pipe, const struct xddm_vertex_setup *setup,
        struct xddm_stream *stream, enum xddm_primitive primitive, unsigned int start, unsigned int count,
        const void *indices, unsigned int index_size, int base_vertex);
xddm_vertex_draw_func xddm_vertex_select(void);
void xddm_vertex_pipe_cleanup(struct xddm_vertex_pipe *pipe);
