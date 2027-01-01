/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex processing with SSE instructions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define XDDM_SIMD XDDM_SIMD_SSE
#define XDDM_HOT_ONLY
#define xddm_sample xddm_sample_sse
#define xddm_program_execute xddm_program_execute_sse
#define xddm_vertex_draw xddm_vertex_draw_sse

#include "xddm_program.c"
#include "xddm_sample.c"
#include "xddm_vertex.c"
