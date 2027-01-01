/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Choice of the vertex processing code for the processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define COBJMACROS
#define DIRECT3D_VERSION 0x0900
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <objbase.h>
#include <d3d9types.h>
#include <d3d9caps.h>

#include "xddm_vertex.h"

#ifdef XDDM_SIMD_VERSIONS
HRESULT xddm_vertex_draw_3dnow(struct xddm_vertex_pipe *pipe, const struct xddm_vertex_setup *setup,
        struct xddm_stream *stream, enum xddm_primitive primitive, unsigned int start, unsigned int count,
        const void *indices, unsigned int index_size, int base_vertex);
HRESULT xddm_vertex_draw_sse(struct xddm_vertex_pipe *pipe, const struct xddm_vertex_setup *setup,
        struct xddm_stream *stream, enum xddm_primitive primitive, unsigned int start, unsigned int count,
        const void *indices, unsigned int index_size, int base_vertex);
HRESULT xddm_vertex_draw_sse2(struct xddm_vertex_pipe *pipe, const struct xddm_vertex_setup *setup,
        struct xddm_stream *stream, enum xddm_primitive primitive, unsigned int start, unsigned int count,
        const void *indices, unsigned int index_size, int base_vertex);
#endif

xddm_vertex_draw_func xddm_vertex_select(void)
{
#ifdef XDDM_SIMD_VERSIONS
    if (IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE))
        return xddm_vertex_draw_sse2;
    if (IsProcessorFeaturePresent(PF_XMMI_INSTRUCTIONS_AVAILABLE))
        return xddm_vertex_draw_sse;
    if (IsProcessorFeaturePresent(PF_3DNOW_INSTRUCTIONS_AVAILABLE))
        return xddm_vertex_draw_3dnow;
#endif
    return xddm_vertex_draw;
}
