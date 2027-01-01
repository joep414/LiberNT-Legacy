/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Command stream of an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define DIRECT3D_VERSION 0x0900
#include <assert.h>
#include <string.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <d3dhal.h>

#include "xddm_stream.h"

C_ASSERT(sizeof(D3DHAL_DP2COMMAND) == 4);
C_ASSERT(sizeof(D3DHAL_DP2SETMATERIAL) == 17 * sizeof(float));
C_ASSERT(sizeof(D3DHAL_DP2SETTRANSFORM) == 68);
C_ASSERT(sizeof(D3DHAL_DP2DRAWPRIMITIVE) == 12);
C_ASSERT(sizeof(D3DHAL_DP2DRAWINDEXEDPRIMITIVE) == 24);
C_ASSERT(sizeof(D3DVERTEXELEMENT9) == 8);

#define XDDM_DECLARATION 1
#define STREAM_DRAW_SIZE (4 * sizeof(D3DHAL_DP2COMMAND) + sizeof(D3DHAL_DP2VERTEXSHADER) \
        + sizeof(D3DHAL_DP2SETSTREAMSOURCEUM) + sizeof(D3DHAL_DP2SETINDICES) + sizeof(D3DHAL_DP2DRAWINDEXEDPRIMITIVE))

static const struct
{
    BYTE create, set, destroy;
}
shader_tokens[XDDM_SHADER_TYPES] =
{
    { D3DDP2OP_CREATEPIXELSHADER, D3DDP2OP_SETPIXELSHADER, D3DDP2OP_DELETEPIXELSHADER },
    { D3DDP2OP_CREATEVERTEXSHADERFUNC, D3DDP2OP_SETVERTEXSHADERFUNC, D3DDP2OP_DELETEVERTEXSHADERFUNC },
};

static const struct
{
    WORD offset, size, count;
    BYTE token;
}
constant_banks[XDDM_CONSTANT_TYPES] =
{
    { FIELD_OFFSET(struct xddm_stream, pixel_floats), 16, XDDM_PIXEL_CONSTANTS, D3DDP2OP_SETPIXELSHADERCONST },
    { FIELD_OFFSET(struct xddm_stream, pixel_integers), 16, XDDM_FLOW_CONSTANTS, D3DDP2OP_SETPIXELSHADERCONSTI },
    { FIELD_OFFSET(struct xddm_stream, pixel_booleans), 4, XDDM_FLOW_CONSTANTS, D3DDP2OP_SETPIXELSHADERCONSTB },
    { FIELD_OFFSET(struct xddm_stream, vertex_floats), 16, XDDM_VERTEX_CONSTANTS, D3DDP2OP_SETVERTEXSHADERCONST },
    { FIELD_OFFSET(struct xddm_stream, vertex_integers), 16, XDDM_FLOW_CONSTANTS, D3DDP2OP_SETVERTEXSHADERCONSTI },
    { FIELD_OFFSET(struct xddm_stream, vertex_booleans), 4, XDDM_FLOW_CONSTANTS, D3DDP2OP_SETVERTEXSHADERCONSTB },
};

C_ASSERT(FIELD_OFFSET(struct xddm_stream, vertex_booleans) <= 0xffff);

static BOOL test_and_set_known(BYTE *known, DWORD index)
{
    BYTE mask = 1 << (index % 8);
    BOOL was_known = !!(known[index / 8] & mask);

    known[index / 8] |= mask;
    return was_known;
}

void xddm_stream_forget_targets(struct xddm_stream *stream)
{
    memset(stream->target_known, 0, sizeof(stream->target_known));
    stream->depth_known = FALSE;
}

void xddm_stream_forget(struct xddm_stream *stream)
{
    memset(stream->render_state_known, 0, sizeof(stream->render_state_known));
    memset(stream->stage_state_known, 0, sizeof(stream->stage_state_known));
    stream->transform_known = stream->plane_known = 0;
    stream->light_known = stream->light_created = stream->light_enabled = 0;
    stream->material_known = stream->viewport_known = FALSE;
    stream->depth_range_known = stream->w_range_known = stream->scissor_known = FALSE;
    memset(stream->constant_known, 0, sizeof(stream->constant_known));
    memset(stream->shader_known, 0, sizeof(stream->shader_known));
    stream->vertex_format_known = FALSE;
    xddm_stream_forget_targets(stream);
    stream->source_known = stream->indices_known = FALSE;
    stream->sources_known = stream->dividers_known = 0;
}

static void stream_rewind(struct xddm_stream *stream)
{
    stream->command_size = 0;
    stream->vertex_size = 0;
    stream->vertex_count = 0;
    stream->first_vertex = 0;
    stream->buffer = NULL;
    stream->vertex_offset = 0;
    stream->index_count = 0;
    stream->source_known = FALSE;
    stream->open_token = 0;
}

void xddm_stream_init(struct xddm_stream *stream, void *commands, DWORD command_capacity,
        void *vertices, DWORD vertex_capacity, xddm_submit submit, void *owner)
{
    memset(stream, 0, sizeof(*stream));
    stream->submit = submit;
    stream->owner = owner;
    stream->result = DD_OK;
    stream->commands = commands;
    stream->command_capacity = command_capacity;
    stream->vertices = vertices;
    stream->vertex_capacity = vertex_capacity;
    stream->vertex_limit = XDDM_MAX_VERTICES;
}

/* A driver refuses a whole batch that holds more vertices than it asked for, 0 means it does not care */
void xddm_stream_limit_vertices(struct xddm_stream *stream, DWORD count)
{
    assert(!stream->vertex_count);
    stream->vertex_limit = count ? min(max(count, XDDM_MIN_VERTICES), XDDM_MAX_VERTICES) : XDDM_MAX_VERTICES;
}

void xddm_stream_use_buffers(struct xddm_stream *stream, WORD *indices, DWORD index_capacity, DWORD index_buffer)
{
    assert(!stream->command_size && !stream->vertex_count);
    stream->indices = indices;
    stream->index_capacity = index_capacity;
    stream->index_buffer = index_buffer;
}

void xddm_stream_use_declarations(struct xddm_stream *stream)
{
    assert(stream->indices && !stream->command_size && !stream->vertex_count);
    stream->declarations = TRUE;
}

static HRESULT stream_submit(struct xddm_stream *stream)
{
    struct xddm_batch batch;
    DWORD error_offset;
    HRESULT hr;

    batch.commands = stream->commands;
    batch.command_offset = 0;
    batch.vertices = stream->buffer ? NULL : stream->vertices;
    batch.buffer = stream->buffer;
    batch.vertex_offset = stream->vertex_offset;
    batch.fvf = stream->fvf & XDDM_DECLARATION ? 0 : stream->fvf;
    batch.stride = stream->stride;
    batch.vertex_count = stream->vertex_count;
    for (;;)
    {
        batch.command_size = stream->command_size - batch.command_offset;
        error_offset = batch.command_offset;
        hr = stream->submit(stream->owner, &batch, &error_offset);
        if (hr != DDERR_WASSTILLDRAWING)
            break;
        if (error_offset > batch.command_offset && error_offset < stream->command_size)
            batch.command_offset = error_offset;
    }
    stream_rewind(stream);
    if (FAILED(hr))
    {
        stream->result = hr;
        xddm_stream_forget(stream);
    }
    return hr;
}

HRESULT xddm_stream_flush(struct xddm_stream *stream)
{
    if (stream->command_size)
        return stream_submit(stream);
    stream_rewind(stream);
    return DD_OK;
}

static void *stream_append(struct xddm_stream *stream, BYTE token, WORD count, DWORD size)
{
    D3DHAL_DP2COMMAND *command;

    assert(size <= stream->command_capacity - sizeof(*command));
    if (size + sizeof(*command) > stream->command_capacity - stream->command_size)
        xddm_stream_flush(stream);
    command = (D3DHAL_DP2COMMAND *)(stream->commands + stream->command_size);
    command->bCommand = token;
    command->bReserved = 0;
    command->wStateCount = count;
    stream->open_token = token;
    stream->open_command = stream->command_size;
    stream->command_size += sizeof(*command) + size;
    return command + 1;
}

static void *stream_append_state(struct xddm_stream *stream, BYTE token, DWORD size)
{
    D3DHAL_DP2COMMAND *command = (D3DHAL_DP2COMMAND *)(stream->commands + stream->open_command);
    void *data;

    if (stream->open_token != token || command->wStateCount == 0xffff
            || size > stream->command_capacity - stream->command_size)
        return stream_append(stream, token, 1, size);
    ++command->wStateCount;
    data = stream->commands + stream->command_size;
    stream->command_size += size;
    return data;
}

void xddm_stream_render_state(struct xddm_stream *stream, DWORD state, DWORD value)
{
    D3DHAL_DP2RENDERSTATE data;

    assert(state < XDDM_RENDER_STATES);
    if (stream->render_states[state] == value && (stream->render_state_known[state / 8] & (1 << (state % 8))))
        return;
    data.RenderState = state;
    data.dwState = value;
    memcpy(stream_append_state(stream, D3DDP2OP_RENDERSTATE, sizeof(data)), &data, sizeof(data));
    test_and_set_known(stream->render_state_known, state);
    stream->render_states[state] = value;
}

void xddm_stream_forget_stage_state(struct xddm_stream *stream, DWORD stage, DWORD state)
{
    assert(stage < XDDM_STAGES + XDDM_VERTEX_STAGES && state < XDDM_STAGE_STATES);
    stream->stage_state_known[stage][state / 8] &= ~(1 << (state % 8));
}

void xddm_stream_stage_state(struct xddm_stream *stream, DWORD stage, DWORD state, DWORD value)
{
    D3DHAL_DP2TEXTURESTAGESTATE data;

    assert(stage < XDDM_STAGES + XDDM_VERTEX_STAGES && state < XDDM_STAGE_STATES);
    if (stream->stage_states[stage][state] == value
            && (stream->stage_state_known[stage][state / 8] & (1 << (state % 8))))
        return;
    data.wStage = stage < XDDM_VERTEX_STAGE ? stage : D3DVERTEXTEXTURESAMPLER0 + stage - XDDM_VERTEX_STAGE;
    data.TSState = state;
    data.dwValue = value;
    memcpy(stream_append_state(stream, D3DDP2OP_TEXTURESTAGESTATE, sizeof(data)), &data, sizeof(data));
    test_and_set_known(stream->stage_state_known[stage], state);
    stream->stage_states[stage][state] = value;
}

void xddm_stream_viewport(struct xddm_stream *stream, const RECT *rect)
{
    D3DHAL_DP2VIEWPORTINFO data;

    if (stream->viewport_known && !memcmp(&stream->viewport, rect, sizeof(*rect)))
        return;
    data.dwX = rect->left;
    data.dwY = rect->top;
    data.dwWidth = rect->right - rect->left;
    data.dwHeight = rect->bottom - rect->top;
    memcpy(stream_append(stream, D3DDP2OP_VIEWPORTINFO, 1, sizeof(data)), &data, sizeof(data));
    stream->viewport = *rect;
    stream->viewport_known = TRUE;
}

static void stream_range(struct xddm_stream *stream, BYTE token, float *shadow, BOOL *known, float low, float high)
{
    const float data[2] = {low, high};

    if (*known && !memcmp(shadow, data, sizeof(data)))
        return;
    memcpy(stream_append(stream, token, 1, sizeof(data)), data, sizeof(data));
    memcpy(shadow, data, sizeof(data));
    *known = TRUE;
}

void xddm_stream_depth_range(struct xddm_stream *stream, float min_z, float max_z)
{
    stream_range(stream, D3DDP2OP_ZRANGE, stream->depth_range, &stream->depth_range_known, min_z, max_z);
}

void xddm_stream_w_range(struct xddm_stream *stream, float near_w, float far_w)
{
    stream_range(stream, D3DDP2OP_WINFO, stream->w_range, &stream->w_range_known, near_w, far_w);
}

static void stream_target(struct xddm_stream *stream, DWORD index, DWORD colour)
{
    const D3DHAL_DP2SETRENDERTARGET2 data = {index, colour};

    if (stream->target_known[index] && stream->targets[index] == colour)
        return;
    memcpy(stream_append(stream, D3DDP2OP_SETRENDERTARGET2, 1, sizeof(data)), &data, sizeof(data));
    stream->targets[index] = colour;
    stream->target_known[index] = TRUE;
    if (!index)
        stream->viewport_known = stream->scissor_known = FALSE;
}

void xddm_stream_extra_target(struct xddm_stream *stream, DWORD index, DWORD colour)
{
    assert(stream->declarations && index && index < XDDM_TARGETS);
    stream_target(stream, index, colour);
}

void xddm_stream_targets(struct xddm_stream *stream, DWORD colour, DWORD depth)
{
    const D3DHAL_DP2SETRENDERTARGET data = {colour, depth};
    BOOL depth_current = stream->depth_known && stream->depth == depth;

    if (stream->declarations)
    {
        stream_target(stream, 0, colour);
        if (!depth_current)
            memcpy(stream_append(stream, D3DDP2OP_SETDEPTHSTENCIL, 1, sizeof(depth)), &depth, sizeof(depth));
    }
    else if (!depth_current || !stream->target_known[0] || stream->targets[0] != colour)
    {
        memcpy(stream_append(stream, D3DDP2OP_SETRENDERTARGET, 1, sizeof(data)), &data, sizeof(data));
        stream->targets[0] = colour;
        stream->target_known[0] = TRUE;
        stream->viewport_known = FALSE;
    }
    stream->depth = depth;
    stream->depth_known = TRUE;
}

void xddm_stream_scissor(struct xddm_stream *stream, const RECT *rect)
{
    if (stream->scissor_known && !memcmp(&stream->scissor, rect, sizeof(*rect)))
        return;
    memcpy(stream_append(stream, D3DDP2OP_SETSCISSORRECT, 1, sizeof(*rect)), rect, sizeof(*rect));
    stream->scissor = *rect;
    stream->scissor_known = TRUE;
}

void xddm_stream_transform(struct xddm_stream *stream, enum xddm_transform transform, const float *matrix)
{
    static const WORD states[XDDM_TRANSFORMS] =
    {
        D3DTS_VIEW, D3DTS_PROJECTION,
        D3DTRANSFORMSTATE_WORLD_DX7, D3DTRANSFORMSTATE_WORLD1_DX7, D3DTRANSFORMSTATE_WORLD2_DX7, D3DTRANSFORMSTATE_WORLD3_DX7,
        D3DTS_TEXTURE0, D3DTS_TEXTURE1, D3DTS_TEXTURE2, D3DTS_TEXTURE3,
        D3DTS_TEXTURE4, D3DTS_TEXTURE5, D3DTS_TEXTURE6, D3DTS_TEXTURE7,
    };
    DWORD state;
    BYTE *data;

    assert(transform < XDDM_TRANSFORMS);
    if ((stream->transform_known & (1u << transform))
            && !memcmp(stream->transforms[transform], matrix, sizeof(stream->transforms[transform])))
        return;
    state = states[transform];
    if (stream->indices && transform >= XDDM_TRANSFORM_WORLD && transform < XDDM_TRANSFORM_TEXTURE)
        state = D3DTS_WORLDMATRIX(transform - XDDM_TRANSFORM_WORLD);
    data = stream_append(stream, D3DDP2OP_SETTRANSFORM, 1, sizeof(D3DHAL_DP2SETTRANSFORM));
    memcpy(data, &state, sizeof(state));
    memcpy(data + sizeof(state), matrix, sizeof(stream->transforms[transform]));
    memcpy(stream->transforms[transform], matrix, sizeof(stream->transforms[transform]));
    stream->transform_known |= 1u << transform;
}

void xddm_stream_material(struct xddm_stream *stream, const float *material)
{
    if (stream->material_known && !memcmp(stream->material, material, sizeof(stream->material)))
        return;
    memcpy(stream_append(stream, D3DDP2OP_SETMATERIAL, 1, sizeof(stream->material)), material, sizeof(stream->material));
    memcpy(stream->material, material, sizeof(stream->material));
    stream->material_known = TRUE;
}

void xddm_stream_clip_plane(struct xddm_stream *stream, DWORD index, const float *plane)
{
    BYTE *data;

    assert(index < XDDM_CLIP_PLANES);
    if ((stream->plane_known & (1u << index)) && !memcmp(stream->planes[index], plane, sizeof(stream->planes[index])))
        return;
    data = stream_append(stream, D3DDP2OP_SETCLIPPLANE, 1, sizeof(index) + sizeof(stream->planes[index]));
    memcpy(data, &index, sizeof(index));
    memcpy(data + sizeof(index), plane, sizeof(stream->planes[index]));
    memcpy(stream->planes[index], plane, sizeof(stream->planes[index]));
    stream->plane_known |= 1u << index;
}

static void stream_set_light(struct xddm_stream *stream, DWORD index, DWORD type, const D3DLIGHT7 *light)
{
    const D3DHAL_DP2SETLIGHT header = {index, type};
    BYTE *data = stream_append(stream, D3DDP2OP_SETLIGHT, 1, sizeof(header) + (light ? sizeof(*light) : 0));

    memcpy(data, &header, sizeof(header));
    if (light)
        memcpy(data + sizeof(header), light, sizeof(*light));
}

void xddm_stream_light(struct xddm_stream *stream, DWORD index, const struct xddm_light *light)
{
    DWORD mask = 1u << index;
    D3DLIGHT7 data;

    assert(index < XDDM_LIGHTS);
    if (!light)
    {
        if (stream->light_enabled & mask)
            stream_set_light(stream, index, D3DHAL_SETLIGHT_DISABLE, NULL);
        stream->light_enabled &= ~mask;
        return;
    }
    if (!(stream->light_created & mask))
        memcpy(stream_append(stream, D3DDP2OP_CREATELIGHT, 1, sizeof(index)), &index, sizeof(index));
    stream->light_created |= mask;
    if (!(stream->light_known & mask) || memcmp(&stream->lights[index], light, sizeof(*light)))
    {
        memset(&data, 0, sizeof(data));
        data.dltType = light->type;
        memcpy(&data.dcvDiffuse, light->diffuse, sizeof(light->diffuse));
        memcpy(&data.dcvSpecular, light->specular, sizeof(light->specular));
        memcpy(&data.dcvAmbient, light->ambient, sizeof(light->ambient));
        memcpy(&data.dvPosition, light->position, sizeof(light->position));
        memcpy(&data.dvDirection, light->direction, sizeof(light->direction));
        data.dvRange = light->range;
        data.dvFalloff = light->falloff;
        data.dvAttenuation0 = light->attenuation[0];
        data.dvAttenuation1 = light->attenuation[1];
        data.dvAttenuation2 = light->attenuation[2];
        data.dvTheta = light->theta;
        data.dvPhi = light->phi;
        stream_set_light(stream, index, D3DHAL_SETLIGHT_DATA, &data);
        stream->lights[index] = *light;
        stream->light_known |= mask;
    }
    if (!(stream->light_enabled & mask))
        stream_set_light(stream, index, D3DHAL_SETLIGHT_ENABLE, NULL);
    stream->light_enabled |= mask;
}

void xddm_stream_clear(struct xddm_stream *stream, DWORD flags, DWORD colour, float depth, DWORD stencil,
        const RECT *rects, unsigned int count)
{
    const DWORD header_size = FIELD_OFFSET(D3DHAL_DP2CLEAR, Rects);
    unsigned int limit, chunk;
    D3DHAL_DP2CLEAR data;
    BYTE *target;

    limit = min((stream->command_capacity - sizeof(D3DHAL_DP2COMMAND) - header_size) / sizeof(*rects), 0xffff);
    data.dwFlags = flags;
    data.dwFillColor = colour;
    data.dvFillDepth = depth;
    data.dwFillStencil = stencil;
    for (; count; count -= chunk, rects += chunk)
    {
        chunk = min(count, limit);
        target = stream_append(stream, D3DDP2OP_CLEAR, chunk, header_size + chunk * sizeof(*rects));
        memcpy(target, &data, header_size);
        memcpy(target + header_size, rects, chunk * sizeof(*rects));
    }
}

static BYTE *stream_begin_creation(struct xddm_stream *stream, BYTE token, const DWORD *header, DWORD header_size,
        DWORD size)
{
    BYTE *target;

    if (size > stream->command_capacity - sizeof(D3DHAL_DP2COMMAND) - header_size)
        return NULL;
    xddm_stream_flush(stream);
    target = stream_append(stream, token, 1, header_size + size);
    memcpy(target, header, header_size);
    return target + header_size;
}

static HRESULT stream_create(struct xddm_stream *stream, BYTE token, DWORD handle, DWORD length, const void *body,
        DWORD size)
{
    const DWORD header[2] = {handle, length};
    BYTE *target = stream_begin_creation(stream, token, header, sizeof(header), size);

    if (!target)
        return DDERR_OUTOFMEMORY;
    memcpy(target, body, size);
    return xddm_stream_flush(stream);
}

static void stream_append_dword(struct xddm_stream *stream, BYTE token, DWORD value)
{
    memcpy(stream_append(stream, token, 1, sizeof(value)), &value, sizeof(value));
}

HRESULT xddm_stream_create_shader(struct xddm_stream *stream, enum xddm_shader_type type, DWORD handle,
        const DWORD *code, DWORD size)
{
    return stream_create(stream, shader_tokens[type].create, handle, size, code, size);
}

HRESULT xddm_stream_create_declared_shader(struct xddm_stream *stream, DWORD handle, const DWORD *declaration,
        DWORD declaration_size, const DWORD *code, DWORD code_size)
{
    const D3DHAL_DP2CREATEVERTEXSHADER header = {handle, declaration_size, code_size};
    BYTE *target;

    assert(stream->indices && !stream->declarations);
    if (code_size > stream->command_capacity
            || !(target = stream_begin_creation(stream, D3DDP2OP_CREATEVERTEXSHADER, (const DWORD *)&header,
            sizeof(header), declaration_size + code_size)))
        return DDERR_OUTOFMEMORY;
    memcpy(target, declaration, declaration_size);
    memcpy(target + declaration_size, code, code_size);
    return xddm_stream_flush(stream);
}

static BOOL stream_vertex_format(struct xddm_stream *stream, DWORD format)
{
    if (stream->vertex_format_known && stream->vertex_format == format)
        return FALSE;
    stream_append_dword(stream, stream->declarations ? D3DDP2OP_SETVERTEXSHADERDECL : D3DDP2OP_SETVERTEXSHADER, format);
    stream->vertex_format = format;
    return stream->vertex_format_known = TRUE;
}

BOOL xddm_stream_shader(struct xddm_stream *stream, enum xddm_shader_type type, DWORD handle)
{
    if (type == XDDM_VERTEX_SHADER && !stream->declarations)
        return stream_vertex_format(stream, handle);
    if (stream->shader_known[type] && stream->shaders[type] == handle)
        return FALSE;
    stream_append_dword(stream, shader_tokens[type].set, handle);
    stream->shaders[type] = handle;
    return stream->shader_known[type] = TRUE;
}

static void stream_forget_vertex_format(struct xddm_stream *stream, DWORD format)
{
    if (stream->vertex_format == format)
        stream->vertex_format_known = FALSE;
}

void xddm_stream_delete_shader(struct xddm_stream *stream, enum xddm_shader_type type, DWORD handle)
{
    if (type == XDDM_VERTEX_SHADER && !stream->declarations)
    {
        stream_forget_vertex_format(stream, handle);
        stream_append_dword(stream, D3DDP2OP_DELETEVERTEXSHADER, handle);
        return;
    }
    if (!stream->shader_known[type] || stream->shaders[type] == handle)
        xddm_stream_shader(stream, type, 0);
    stream_append_dword(stream, shader_tokens[type].destroy, handle);
}

HRESULT xddm_stream_create_declaration(struct xddm_stream *stream, DWORD handle, const void *elements,
        DWORD count)
{
    assert(stream->declarations && (handle & XDDM_DECLARATION));
    return stream_create(stream, D3DDP2OP_CREATEVERTEXSHADERDECL, handle, count, elements, count * sizeof(D3DVERTEXELEMENT9));
}

void xddm_stream_delete_declaration(struct xddm_stream *stream, DWORD handle)
{
    stream_forget_vertex_format(stream, handle);
    stream_append_dword(stream, D3DDP2OP_DELETEVERTEXSHADERDECL, handle);
}

void xddm_stream_forget_constant(struct xddm_stream *stream, enum xddm_constants type, DWORD index)
{
    assert(index < constant_banks[type].count);
    stream->constant_known[type][index / 8] &= ~(1 << (index % 8));
}

void xddm_stream_constants(struct xddm_stream *stream, enum xddm_constants type, DWORD first, const void *values,
        DWORD count)
{
    const DWORD size = constant_banks[type].size;
    BYTE *shadow = (BYTE *)stream + constant_banks[type].offset, *known = stream->constant_known[type], *target;
    const BYTE *data = values;
    DWORD last, i;

    assert(first <= constant_banks[type].count && count <= constant_banks[type].count - first);
    for (; count; ++first, --count, data += size)
    {
        if (!(known[first / 8] & (1 << (first % 8))) || memcmp(shadow + first * size, data, size))
            break;
    }
    for (; count; --count)
    {
        last = first + count - 1;
        if (!(known[last / 8] & (1 << (last % 8))) || memcmp(shadow + last * size, data + (count - 1) * size, size))
            break;
    }
    if (!count)
        return;
    target = stream_append(stream, constant_banks[type].token, 1, 2 * sizeof(DWORD) + count * size);
    memcpy(target, &first, sizeof(first));
    memcpy(target + sizeof(first), &count, sizeof(count));
    memcpy(target + 2 * sizeof(DWORD), data, count * size);
    memcpy(shadow + first * size, data, count * size);
    for (i = first; i < first + count; ++i)
        test_and_set_known(known, i);
}

void xddm_stream_create_query(struct xddm_stream *stream, DWORD query, DWORD type)
{
    const DWORD data[2] = {query, type};

    memcpy(stream_append(stream, D3DDP2OP_CREATEQUERY, 1, sizeof(data)), data, sizeof(data));
}

void xddm_stream_delete_query(struct xddm_stream *stream, DWORD query)
{
    stream_append_dword(stream, D3DDP2OP_DELETEQUERY, query);
}

void xddm_stream_issue_query(struct xddm_stream *stream, DWORD query, DWORD flags)
{
    const DWORD data[2] = {query, flags};

    memcpy(stream_append(stream, D3DDP2OP_ISSUEQUERY, 1, sizeof(data)), data, sizeof(data));
}

void xddm_stream_generate_mipmaps(struct xddm_stream *stream, DWORD texture, DWORD filter)
{
    const DWORD data[2] = {texture, filter};

    memcpy(stream_append(stream, D3DDP2OP_GENERATEMIPSUBLEVELS, 1, sizeof(data)), data, sizeof(data));
}

HRESULT xddm_stream_poll(struct xddm_stream *stream)
{
    if (!stream->command_size)
        stream_rewind(stream);
    return stream_submit(stream);
}

DWORD xddm_primitive_count(enum xddm_primitive primitive, DWORD count)
{
    switch (primitive)
    {
        case XDDM_POINT_LIST: return count;
        case XDDM_LINE_LIST: return count / 2;
        case XDDM_LINE_STRIP: return count > 1 ? count - 1 : 0;
        case XDDM_TRIANGLE_LIST: return count / 3;
        default: return count > 2 ? count - 2 : 0;
    }
}

DWORD xddm_primitive_vertices(enum xddm_primitive primitive, DWORD count)
{
    switch (primitive)
    {
        case XDDM_POINT_LIST:
            return count;
        case XDDM_LINE_LIST:
            return count * 2;
        case XDDM_LINE_STRIP:
            return count + 1;
        case XDDM_TRIANGLE_LIST:
            return count * 3;
        case XDDM_TRIANGLE_STRIP:
        case XDDM_TRIANGLE_FAN:
            return count + 2;
    }
    assert(0);
    return 0;
}

DWORD xddm_stream_index_limit(const struct xddm_stream *stream)
{
    return stream->indices ? stream->index_capacity : (stream->command_capacity - 64) / sizeof(WORD);
}

DWORD xddm_stream_vertex_limit(const struct xddm_stream *stream, DWORD stride)
{
    return min(stream->vertex_capacity / stride, stream->vertex_limit);
}

static void stream_divider(struct xddm_stream *stream, DWORD index, DWORD divider)
{
    const D3DHAL_DP2SETSTREAMSOURCEFREQ data = {index, divider};
    const DWORD mask = 1u << index;

    if (stream->dividers_known & mask ? stream->sources[index].divider == divider
            : divider == 1 && !(stream->divided & mask))
        return;
    memcpy(stream_append(stream, D3DDP2OP_SETSTREAMSOURCEFREQ, 1, sizeof(data)), &data, sizeof(data));
    stream->sources[index].divider = divider;
    stream->dividers_known |= mask;
    stream->divided = divider == 1 ? stream->divided & ~mask : stream->divided | mask;
}

static void stream_reset_dividers(struct xddm_stream *stream, DWORD first)
{
    for (; stream->divided >> first; ++first)
        stream_divider(stream, first, 1);
}

BYTE *xddm_stream_begin(struct xddm_stream *stream, DWORD fvf, DWORD stride, DWORD vertex_count, DWORD index_count)
{
    DWORD index_capacity = stream->indices ? stream->index_capacity : stream->command_capacity / sizeof(WORD);
    DWORD command_size;
    BYTE *vertices;

    assert(stride && vertex_count);
    if (vertex_count > xddm_stream_vertex_limit(stream, stride)
            || index_count > index_capacity)
        return NULL;
    command_size = stream->indices ? STREAM_DRAW_SIZE
            : sizeof(D3DHAL_DP2COMMAND) + sizeof(D3DHAL_DP2POINTS) + index_count * sizeof(WORD);
    if (command_size > stream->command_capacity)
        return NULL;
    stream_reset_dividers(stream, 0);
    if (stream->buffer || (stream->vertex_count && (stream->fvf != fvf || stream->stride != stride))
            || vertex_count > stream->vertex_limit - min(stream->vertex_count, stream->vertex_limit)
            || vertex_count * stride > stream->vertex_capacity - stream->vertex_size
            || command_size > stream->command_capacity - stream->command_size
            || (stream->indices && index_count > stream->index_capacity - stream->index_count))
        xddm_stream_flush(stream);
    stream->fvf = fvf;
    stream->stride = stride;
    stream->first_vertex = stream->vertex_count;
    vertices = stream->vertices + stream->vertex_size;
    stream->vertex_count += vertex_count;
    stream->vertex_size += vertex_count * stride;
    return vertices;
}

void xddm_stream_trim(struct xddm_stream *stream, DWORD unused_count)
{
    assert(unused_count <= stream->vertex_count - stream->first_vertex);
    stream->vertex_count -= unused_count;
    stream->vertex_size -= unused_count * stream->stride;
}

static void stream_indices(struct xddm_stream *stream, DWORD buffer, DWORD size)
{
    const D3DHAL_DP2SETINDICES data = {buffer, size};

    if (stream->indices_known && stream->current_indices == buffer && stream->current_index_size == size)
        return;
    memcpy(stream_append(stream, D3DDP2OP_SETINDICES, 1, sizeof(data)), &data, sizeof(data));
    stream->current_indices = buffer;
    stream->current_index_size = size;
    stream->indices_known = TRUE;
}

static void stream_draw_memory(struct xddm_stream *stream, enum xddm_primitive primitive, DWORD count,
        const WORD *indices)
{
    const D3DHAL_DP2SETSTREAMSOURCEUM source = {0, stream->stride};
    D3DHAL_DP2DRAWINDEXEDPRIMITIVE indexed;
    D3DHAL_DP2DRAWPRIMITIVE direct;
    DWORD index_count;

    stream_vertex_format(stream, stream->fvf);
    if (!stream->source_known)
        memcpy(stream_append(stream, D3DDP2OP_SETSTREAMSOURCEUM, 1, sizeof(source)), &source, sizeof(source));
    stream->source_known = TRUE;
    stream->sources_known = 0;
    if (!indices)
    {
        direct.primType = (D3DPRIMITIVETYPE)primitive;
        direct.VStart = stream->first_vertex;
        direct.PrimitiveCount = count;
        memcpy(stream_append(stream, D3DDP2OP_DRAWPRIMITIVE, 1, sizeof(direct)), &direct, sizeof(direct));
        return;
    }
    stream_indices(stream, stream->index_buffer, sizeof(*indices));
    index_count = xddm_primitive_vertices(primitive, count);
    assert(index_count <= stream->index_capacity - stream->index_count);
    memcpy(stream->indices + stream->index_count, indices, index_count * sizeof(*indices));
    indexed.primType = (D3DPRIMITIVETYPE)primitive;
    indexed.BaseVertexIndex = stream->first_vertex;
    indexed.MinIndex = 0;
    indexed.NumVertices = stream->vertex_count - stream->first_vertex;
    indexed.StartIndex = stream->index_count;
    indexed.PrimitiveCount = count;
    stream->index_count += index_count;
    memcpy(stream_append(stream, D3DDP2OP_DRAWINDEXEDPRIMITIVE, 1, sizeof(indexed)), &indexed, sizeof(indexed));
}

static void stream_draw_inline(struct xddm_stream *stream, enum xddm_primitive primitive, WORD start, DWORD count,
        const WORD *indices)
{
    static const BYTE direct[] =
    {
        0, D3DDP2OP_POINTS, D3DDP2OP_LINELIST, D3DDP2OP_LINESTRIP,
        D3DDP2OP_TRIANGLELIST, D3DDP2OP_TRIANGLESTRIP, D3DDP2OP_TRIANGLEFAN,
    };
    static const BYTE indexed[] =
    {
        0, 0, D3DDP2OP_INDEXEDLINELIST2, D3DDP2OP_INDEXEDLINESTRIP,
        D3DDP2OP_INDEXEDTRIANGLELIST2, D3DDP2OP_INDEXEDTRIANGLESTRIP, D3DDP2OP_INDEXEDTRIANGLEFAN,
    };
    D3DHAL_DP2POINTS points;
    DWORD size;
    BYTE *data;

    if (primitive == XDDM_POINT_LIST)
    {
        assert(!indices);
        points.wCount = count;
        points.wVStart = start;
        memcpy(stream_append(stream, D3DDP2OP_POINTS, 1, sizeof(points)), &points, sizeof(points));
        return;
    }
    size = indices ? xddm_primitive_vertices(primitive, count) * sizeof(*indices) : 0;
    data = stream_append(stream, indices ? indexed[primitive] : direct[primitive], count, sizeof(start) + size);
    memcpy(data, &start, sizeof(start));
    memcpy(data + sizeof(start), indices, size);
}

void xddm_stream_draw(struct xddm_stream *stream, enum xddm_primitive primitive, DWORD count, const WORD *indices)
{
    assert(count && count <= 0xffff && stream->vertex_count);
    if (stream->indices)
        stream_draw_memory(stream, primitive, count, indices);
    else
        stream_draw_inline(stream, primitive, stream->first_vertex, count, indices);
}

static void stream_source(struct xddm_stream *stream, DWORD index, const struct xddm_source *source)
{
    const D3DHAL_DP2SETSTREAMSOURCE2 data = {index, source->buffer, source->offset, source->stride};
    const D3DHAL_DP2SETSTREAMSOURCE plain = {index, source->buffer, source->stride};
    struct xddm_source *current = &stream->sources[index];

    if ((stream->sources_known & (1u << index)) && current->buffer == source->buffer
            && current->offset == source->offset && current->stride == source->stride)
        return;
    assert(!source->offset || stream->declarations);
    if (source->offset)
        memcpy(stream_append(stream, D3DDP2OP_SETSTREAMSOURCE2, 1, sizeof(data)), &data, sizeof(data));
    else
        memcpy(stream_append(stream, D3DDP2OP_SETSTREAMSOURCE, 1, sizeof(plain)), &plain, sizeof(plain));
    current->buffer = source->buffer;
    current->offset = source->offset;
    current->stride = source->stride;
    stream->sources_known |= 1u << index;
}

static void stream_draw_sources(struct xddm_stream *stream, const struct xddm_buffer_draw *draw)
{
    DWORD i;

    assert(stream->indices && draw->source_count <= XDDM_SOURCES);
    stream_vertex_format(stream, draw->format);
    for (i = 0; i < draw->source_count; ++i)
    {
        stream_source(stream, i, &draw->sources[i]);
        stream_divider(stream, i, draw->sources[i].divider);
    }
    stream_reset_dividers(stream, draw->source_count);
    if (draw->source_count)
        stream->source_known = FALSE;
}

void xddm_stream_draw_buffers(struct xddm_stream *stream, const struct xddm_buffer_draw *draw)
{
    D3DHAL_DP2DRAWINDEXEDPRIMITIVE indexed;
    D3DHAL_DP2DRAWPRIMITIVE direct;
    DWORD index_count = 0;

    assert(draw->source_count);
    stream_draw_sources(stream, draw);
    if (!draw->indices && !draw->index_buffer)
    {
        direct.primType = (D3DPRIMITIVETYPE)draw->primitive;
        direct.VStart = draw->start;
        direct.PrimitiveCount = draw->count;
        memcpy(stream_append(stream, D3DDP2OP_DRAWPRIMITIVE, 1, sizeof(direct)), &direct, sizeof(direct));
        return;
    }
    indexed.primType = (D3DPRIMITIVETYPE)draw->primitive;
    indexed.BaseVertexIndex = draw->base_vertex;
    indexed.MinIndex = draw->min_index;
    indexed.NumVertices = draw->vertex_count;
    indexed.StartIndex = draw->start;
    indexed.PrimitiveCount = draw->count;
    if (draw->indices)
    {
        index_count = xddm_primitive_vertices(draw->primitive, draw->count);
        assert(index_count <= stream->index_capacity);
        if (index_count > stream->index_capacity - stream->index_count
                || sizeof(D3DHAL_DP2SETINDICES) + sizeof(indexed) + 2 * sizeof(D3DHAL_DP2COMMAND)
                > stream->command_capacity - stream->command_size)
            xddm_stream_flush(stream);
        memcpy(stream->indices + stream->index_count, draw->indices, index_count * sizeof(*draw->indices));
        indexed.StartIndex = stream->index_count;
        stream_indices(stream, stream->index_buffer, sizeof(*draw->indices));
    }
    else
    {
        stream_indices(stream, draw->index_buffer, draw->index_size);
    }
    memcpy(stream_append(stream, D3DDP2OP_DRAWINDEXEDPRIMITIVE, 1, sizeof(indexed)), &indexed, sizeof(indexed));
    stream->index_count += index_count;
}

void xddm_stream_draw_vertices(struct xddm_stream *stream, const struct xddm_buffer *buffer,
        const struct xddm_buffer_draw *draw)
{
    const DWORD base = draw->indices ? draw->base_vertex : draw->start, end = draw->min_index + draw->vertex_count;
    const DWORD corners = xddm_primitive_vertices(draw->primitive, 1);
    const DWORD limit = xddm_stream_index_limit(stream);
    DWORD window = XDDM_MAX_VERTICES / 2, origin, offset, size, count, i;
    const WORD *indices = draw->indices;

    while (window > stream->vertex_limit / 2)
        window /= 2;
    origin = base & ~(window - 1);
    if (base - origin + end > stream->vertex_limit)
        origin = base;
    offset = draw->sources->offset + origin * draw->sources->stride;
    assert(!stream->indices && draw->count <= 0xffff && base - origin + end <= stream->vertex_limit);
    assert(!indices || draw->primitive == XDDM_LINE_LIST || draw->primitive == XDDM_TRIANGLE_LIST
            || xddm_primitive_vertices(draw->primitive, draw->count) <= limit);
    for (i = 0; i < draw->count; i += count)
    {
        count = draw->count - i;
        if (indices && xddm_primitive_vertices(draw->primitive, count) > limit)
            count = limit / corners;
        size = sizeof(D3DHAL_DP2COMMAND) + sizeof(D3DHAL_DP2POINTS)
                + (indices ? xddm_primitive_vertices(draw->primitive, count) * sizeof(*indices) : 0);
        if (size > stream->command_capacity - stream->command_size || (stream->vertex_count && (stream->buffer != buffer
                || stream->vertex_offset != offset || stream->fvf != draw->format || stream->stride != draw->sources->stride)))
            xddm_stream_flush(stream);
        stream->buffer = buffer;
        stream->vertex_offset = offset;
        stream->fvf = draw->format;
        stream->stride = draw->sources->stride;
        stream->vertex_count = max(stream->vertex_count, base - origin + end);
        stream_draw_inline(stream, draw->primitive, base - origin, count, indices ? indices + i * corners : NULL);
    }
}

void xddm_stream_draw_patch(struct xddm_stream *stream, const struct xddm_patch *patch,
        const struct xddm_buffer_draw *draw)
{
    const DWORD segments_size = patch->segments ? (patch->triangle ? 3 : 4) * sizeof(float) : 0;
    const DWORD info_size = patch->info ? patch->triangle ? sizeof(D3DTRIPATCH_INFO) : sizeof(D3DRECTPATCH_INFO) : 0;
    const DWORD header[2] = {patch->handle, (patch->segments ? RTPATCHFLAG_HASSEGS : 0) | (patch->info ? RTPATCHFLAG_HASINFO : 0)};
    BYTE *data;

    stream_draw_sources(stream, draw);
    data = stream_append(stream, patch->triangle ? D3DDP2OP_DRAWTRIPATCH : D3DDP2OP_DRAWRECTPATCH, 1,
            sizeof(header) + segments_size + info_size);
    memcpy(data, header, sizeof(header));
    if (patch->segments)
        memcpy(data + sizeof(header), patch->segments, segments_size);
    if (patch->info)
        memcpy(data + sizeof(header) + segments_size, patch->info, info_size);
}

void xddm_stream_delete_patch(struct xddm_stream *stream, DWORD handle)
{
    stream->render_state_known[D3DRS_DELETERTPATCH / 8] &= ~(1 << (D3DRS_DELETERTPATCH % 8));
    xddm_stream_render_state(stream, D3DRS_DELETERTPATCH, handle);
}

BOOL xddm_stream_release_buffer(struct xddm_stream *stream, DWORD buffer)
{
    static const struct xddm_source none;
    BOOL released = FALSE;
    DWORD i;

    for (i = 0; i < XDDM_SOURCES; ++i)
    {
        if (stream->sources[i].buffer != buffer)
            continue;
        stream->source_known = FALSE;
        stream_source(stream, i, &none);
        released = TRUE;
    }
    if (stream->current_indices == buffer)
    {
        stream_indices(stream, 0, sizeof(WORD));
        released = TRUE;
    }
    return released;
}
