/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Command stream of an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define XDDM_RENDER_STATES 256
#define XDDM_STAGES 16
#define XDDM_VERTEX_STAGE 16
#define XDDM_VERTEX_STAGES 4
#define XDDM_STAGE_STATES 64
#define XDDM_LIGHTS 8
#define XDDM_CLIP_PLANES 6
#define XDDM_TRANSFORMS 14
#define XDDM_MAX_VERTICES 0x10000
#define XDDM_MIN_VERTICES 64
#define XDDM_PIXEL_CONSTANTS 224
#define XDDM_VERTEX_CONSTANTS 256
#define XDDM_FLOW_CONSTANTS 16
#define XDDM_TARGETS 4
#define XDDM_SOURCES 16

enum xddm_primitive
{
    XDDM_POINT_LIST = 1,
    XDDM_LINE_LIST,
    XDDM_LINE_STRIP,
    XDDM_TRIANGLE_LIST,
    XDDM_TRIANGLE_STRIP,
    XDDM_TRIANGLE_FAN,
};

enum xddm_shader_type
{
    XDDM_PIXEL_SHADER,
    XDDM_VERTEX_SHADER,
    XDDM_SHADER_TYPES,
};

enum xddm_constants
{
    XDDM_PIXEL_FLOATS,
    XDDM_PIXEL_INTEGERS,
    XDDM_PIXEL_BOOLEANS,
    XDDM_VERTEX_FLOATS,
    XDDM_VERTEX_INTEGERS,
    XDDM_VERTEX_BOOLEANS,
    XDDM_CONSTANT_TYPES,
};

enum xddm_transform
{
    XDDM_TRANSFORM_VIEW,
    XDDM_TRANSFORM_PROJECTION,
    XDDM_TRANSFORM_WORLD,
    XDDM_TRANSFORM_TEXTURE = XDDM_TRANSFORM_WORLD + 4,
};

struct xddm_light
{
    DWORD type;
    float diffuse[4], specular[4], ambient[4];
    float position[3], direction[3];
    float range, falloff, attenuation[3], theta, phi;
};

struct xddm_buffer;

struct xddm_batch
{
    const BYTE *commands;
    DWORD command_offset, command_size;
    const BYTE *vertices;
    const struct xddm_buffer *buffer;
    DWORD vertex_offset, fvf, stride, vertex_count;
};

struct xddm_source
{
    DWORD buffer, offset, stride, divider;
};

struct xddm_buffer_draw
{
    enum xddm_primitive primitive;
    DWORD format, count;
    const struct xddm_source *sources;
    unsigned int source_count;
    const WORD *indices;
    DWORD index_buffer, index_size;
    DWORD base_vertex, min_index, vertex_count, start;
};

struct xddm_patch
{
    BOOL triangle;
    DWORD handle;
    const float *segments;
    const DWORD *info;
};

typedef HRESULT (*xddm_submit)(void *owner, const struct xddm_batch *batch, DWORD *error_offset);

struct xddm_stream
{
    xddm_submit submit;
    void *owner;
    HRESULT result;

    BYTE *commands;
    DWORD command_size, command_capacity;
    BYTE *vertices;
    DWORD vertex_size, vertex_capacity, vertex_limit;
    DWORD fvf, stride, vertex_count, first_vertex;
    const struct xddm_buffer *buffer;
    DWORD vertex_offset;
    WORD *indices;
    DWORD index_count, index_capacity, index_buffer;
    DWORD vertex_format, shaders[XDDM_SHADER_TYPES];
    DWORD pixel_floats[XDDM_PIXEL_CONSTANTS][4], vertex_floats[XDDM_VERTEX_CONSTANTS][4];
    DWORD pixel_integers[XDDM_FLOW_CONSTANTS][4], vertex_integers[XDDM_FLOW_CONSTANTS][4];
    DWORD pixel_booleans[XDDM_FLOW_CONSTANTS], vertex_booleans[XDDM_FLOW_CONSTANTS];
    BYTE constant_known[XDDM_CONSTANT_TYPES][XDDM_VERTEX_CONSTANTS / 8];
    DWORD open_command;
    BYTE open_token;

    DWORD render_states[XDDM_RENDER_STATES];
    DWORD stage_states[XDDM_STAGES + XDDM_VERTEX_STAGES][XDDM_STAGE_STATES];
    BYTE render_state_known[XDDM_RENDER_STATES / 8];
    BYTE stage_state_known[XDDM_STAGES + XDDM_VERTEX_STAGES][XDDM_STAGE_STATES / 8];
    float transforms[XDDM_TRANSFORMS][16];
    float planes[XDDM_CLIP_PLANES][4];
    float material[17];
    struct xddm_light lights[XDDM_LIGHTS];
    RECT viewport, scissor;
    float depth_range[2], w_range[2];
    DWORD targets[XDDM_TARGETS], depth;
    DWORD transform_known, plane_known, light_known, light_created, light_enabled;
    BOOL material_known, viewport_known, depth_range_known, w_range_known, depth_known, scissor_known;
    BOOL target_known[XDDM_TARGETS];
    BOOL declarations, vertex_format_known, shader_known[XDDM_SHADER_TYPES], source_known, indices_known;
    struct xddm_source sources[XDDM_SOURCES];
    DWORD sources_known, dividers_known, divided;
    DWORD current_indices, current_index_size;
};

void xddm_stream_init(struct xddm_stream *stream, void *commands, DWORD command_capacity,
        void *vertices, DWORD vertex_capacity, xddm_submit submit, void *owner);
void xddm_stream_limit_vertices(struct xddm_stream *stream, DWORD count);
void xddm_stream_use_buffers(struct xddm_stream *stream, WORD *indices, DWORD index_capacity, DWORD index_buffer);
void xddm_stream_use_declarations(struct xddm_stream *stream);
void xddm_stream_forget(struct xddm_stream *stream);
void xddm_stream_forget_targets(struct xddm_stream *stream);
HRESULT xddm_stream_flush(struct xddm_stream *stream);
HRESULT xddm_stream_poll(struct xddm_stream *stream);

void xddm_stream_render_state(struct xddm_stream *stream, DWORD state, DWORD value);
void xddm_stream_stage_state(struct xddm_stream *stream, DWORD stage, DWORD state, DWORD value);
void xddm_stream_forget_stage_state(struct xddm_stream *stream, DWORD stage, DWORD state);
void xddm_stream_viewport(struct xddm_stream *stream, const RECT *rect);
void xddm_stream_depth_range(struct xddm_stream *stream, float min_z, float max_z);
void xddm_stream_w_range(struct xddm_stream *stream, float near_w, float far_w);
void xddm_stream_targets(struct xddm_stream *stream, DWORD colour, DWORD depth);
void xddm_stream_extra_target(struct xddm_stream *stream, DWORD index, DWORD colour);
void xddm_stream_scissor(struct xddm_stream *stream, const RECT *rect);
void xddm_stream_transform(struct xddm_stream *stream, enum xddm_transform transform, const float *matrix);
void xddm_stream_material(struct xddm_stream *stream, const float *material);
void xddm_stream_light(struct xddm_stream *stream, DWORD index, const struct xddm_light *light);
void xddm_stream_clip_plane(struct xddm_stream *stream, DWORD index, const float *plane);
void xddm_stream_clear(struct xddm_stream *stream, DWORD flags, DWORD colour, float depth, DWORD stencil,
        const RECT *rects, unsigned int count);

HRESULT xddm_stream_create_shader(struct xddm_stream *stream, enum xddm_shader_type type, DWORD handle,
        const DWORD *code, DWORD size);
HRESULT xddm_stream_create_declared_shader(struct xddm_stream *stream, DWORD handle, const DWORD *declaration,
        DWORD declaration_size, const DWORD *code, DWORD code_size);
void xddm_stream_delete_shader(struct xddm_stream *stream, enum xddm_shader_type type, DWORD handle);
BOOL xddm_stream_shader(struct xddm_stream *stream, enum xddm_shader_type type, DWORD handle);
void xddm_stream_constants(struct xddm_stream *stream, enum xddm_constants type, DWORD first, const void *values,
        DWORD count);
void xddm_stream_forget_constant(struct xddm_stream *stream, enum xddm_constants type, DWORD index);
HRESULT xddm_stream_create_declaration(struct xddm_stream *stream, DWORD handle, const void *elements,
        DWORD count);
void xddm_stream_delete_declaration(struct xddm_stream *stream, DWORD handle);

void xddm_stream_create_query(struct xddm_stream *stream, DWORD query, DWORD type);
void xddm_stream_delete_query(struct xddm_stream *stream, DWORD query);
void xddm_stream_issue_query(struct xddm_stream *stream, DWORD query, DWORD flags);
void xddm_stream_generate_mipmaps(struct xddm_stream *stream, DWORD texture, DWORD filter);

DWORD xddm_stream_index_limit(const struct xddm_stream *stream);
DWORD xddm_stream_vertex_limit(const struct xddm_stream *stream, DWORD stride);
BYTE *xddm_stream_begin(struct xddm_stream *stream, DWORD fvf, DWORD stride, DWORD vertex_count, DWORD index_count);
void xddm_stream_trim(struct xddm_stream *stream, DWORD unused_count);
void xddm_stream_draw(struct xddm_stream *stream, enum xddm_primitive primitive, DWORD count, const WORD *indices);
DWORD xddm_primitive_count(enum xddm_primitive primitive, DWORD count);
DWORD xddm_primitive_vertices(enum xddm_primitive primitive, DWORD count);
void xddm_stream_draw_buffers(struct xddm_stream *stream, const struct xddm_buffer_draw *draw);
void xddm_stream_draw_vertices(struct xddm_stream *stream, const struct xddm_buffer *buffer,
        const struct xddm_buffer_draw *draw);
void xddm_stream_draw_patch(struct xddm_stream *stream, const struct xddm_patch *patch,
        const struct xddm_buffer_draw *draw);
void xddm_stream_delete_patch(struct xddm_stream *stream, DWORD handle);
BOOL xddm_stream_release_buffer(struct xddm_stream *stream, DWORD buffer);
