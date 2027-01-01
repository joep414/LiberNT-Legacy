/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D state for an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "xddm_vertex.h"

struct xddm_texture_state
{
    DWORD id;
    unsigned int components, lod;
    BOOL mipmapped, colour_key;
};

struct xddm_shader_info
{
    DWORD handle;
    DWORD samplers, coordinates;
    BOOL projects;
    unsigned int constant_count;
    DWORD used[XDDM_VERTEX_CONSTANTS / 32];
    DWORD defined[XDDM_VERTEX_CONSTANTS / 32];
    WORD integers, booleans, defined_integers, defined_booleans;
};

struct xddm_draw_state
{
    const struct wined3d_state *state;
    const struct wined3d_d3d_info *d3d_info;
    const struct wined3d_stream_info *stream_info;
    const struct wined3d_ffp_vs_constants *vs_constants;
    const struct wined3d_ffp_ps_constants *ps_constants;
    const D3DCAPS9 *caps;
    const struct xddm_program *program;
    const struct wined3d_vec4 *float_constants;
    const struct wined3d_ivec4 *integer_constants;
    const BOOL *boolean_constants;
    const struct xddm_shader_info *vertex;
    const struct xddm_vertex_layout *layout;
    const struct xddm_shader_info *pixel;
    const struct wined3d_vec4 *pixel_constants;
    const struct wined3d_ivec4 *pixel_integers;
    const BOOL *pixel_booleans;
    unsigned int level;
    BOOL legacy_lighting;
    DWORD colour, depth, extra_targets[XDDM_TARGETS - 1];
    unsigned int instance;
    LONG width, height;
    struct xddm_texture_state textures[XDDM_STAGES];
    struct xddm_texture_state vertex_textures[XDDM_VERTEX_STAGES];
    const struct xddm_sample_texture *vertex_samples;

    struct wined3d_ffp_vs_settings settings;
    struct xddm_vertex_setup setup;
};

void xddm_state_apply(struct xddm_draw_state *draw, struct xddm_stream *stream);
