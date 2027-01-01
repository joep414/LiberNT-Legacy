/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex shaders run on the processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "xddm_sample.h"

#define XDDM_PROGRAM_INPUTS 16
#define XDDM_SAMPLERS WINED3D_MAX_VERTEX_SAMPLERS
#define XDDM_PROGRAM_CONSTANTS WINED3D_MAX_VS_CONSTS_F

enum xddm_output
{
    XDDM_OUTPUT_POSITION,
    XDDM_OUTPUT_FOG,
    XDDM_OUTPUT_POINT_SIZE,
    XDDM_OUTPUT_DIFFUSE,
    XDDM_OUTPUT_SPECULAR,
    XDDM_OUTPUT_TEXTURE,
    XDDM_OUTPUT_COUNT = XDDM_OUTPUT_TEXTURE + WINED3D_MAX_FFP_TEXTURES,
};

struct xddm_program_run
{
    const struct wined3d_vec4 *constants;
    const struct wined3d_ivec4 *integers;
    const BOOL *booleans;
    const struct xddm_sample_texture *textures;
    float inputs[XDDM_PROGRAM_INPUTS][4];
    float outputs[XDDM_OUTPUT_COUNT][4];
};

struct xddm_program;

struct xddm_program *xddm_program_create(const struct wined3d_shader_frontend *frontend,
        const DWORD *code, size_t size);
void xddm_program_destroy(struct xddm_program *program);
DWORD xddm_program_inputs(const struct xddm_program *program);
BOOL xddm_program_semantic(const struct xddm_program *program, unsigned int input, BYTE *usage, BYTE *usage_index);
size_t xddm_program_code(const struct xddm_program *program, const DWORD *code, size_t size,
        BOOL declare, DWORD *out);
DWORD xddm_program_output(const struct xddm_program *program, enum xddm_output output);
void xddm_program_execute(const struct xddm_program *program, struct xddm_program_run *run);
