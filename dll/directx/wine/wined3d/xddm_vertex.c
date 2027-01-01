/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex processing for an XDDM display driver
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
#include "xddm_simd.h"

#define XDDM_MAX_VERTEX_SIZE 256
#define XDDM_MIN_W 1.0e-20f

#define XDDM_CLIP_LEFT 0x001
#define XDDM_CLIP_RIGHT 0x002
#define XDDM_CLIP_TOP 0x004
#define XDDM_CLIP_BOTTOM 0x008
#define XDDM_CLIP_NEAR 0x010
#define XDDM_CLIP_FAR 0x020
#define XDDM_CLIP_W 0x040
#define XDDM_CLIP_USER 0x080
#define XDDM_CLIP_PLANE_COUNT (7 + XDDM_CLIP_PLANES)
#define XDDM_CLIP_MASK ((1u << XDDM_CLIP_PLANE_COUNT) - 1)
#define XDDM_REJECT_SHIFT 16
#define XDDM_CLIP_INVALID 0x80000000

#define XDDM_POLYGON_VERTICES (3 + XDDM_CLIP_PLANE_COUNT)
#define XDDM_POOL_VERTICES (3 + 2 * XDDM_CLIP_PLANE_COUNT)

#define LAYOUT_STREAM 0x20000000
#define LAYOUT_REGISTER 0x40000000
#define LAYOUT_SKIP 0x50000000
#define LAYOUT_END 0xffffffff
#define LAYOUT_TYPE_SHIFT 16
#define LAYOUT_MAX_SKIP 15u

struct xddm_attribute
{
    const BYTE *data;
    unsigned int stride, components;
    enum wined3d_format_id format;
};

struct xddm_vertex_state
{
    const struct xddm_vertex_setup *setup;
    struct xddm_program_run *run;
    struct xddm_attribute attributes[XDDM_PROGRAM_INPUTS];
    BOOL texture_identity[WINED3D_MAX_FFP_TEXTURES];
    float limits[4];
    float x_scale, x_offset, y_scale, y_offset, z_scale;
    BOOL generates_normal, transformed, point_size;
    unsigned int colours;
    DWORD inputs, fvf, stride;
};

C_ASSERT(WINED3D_FFP_ATTRIBS_COUNT <= XDDM_PROGRAM_INPUTS);

struct xddm_work_vertex
{
    struct xddm_clip_vertex clip;
    int index;
    BYTE data[XDDM_MAX_VERTEX_SIZE];
};

static DWORD pack_channel(float value)
{
    union { float f; DWORD u; } bits;

    if (!(value > 0.0f))
        return 0;
    if (value >= 1.0f)
        return 255;
    bits.f = value * 255.0f + 8388608.0f;
    return bits.u & 0xff;
}

#if XDDM_SIMD < XDDM_SIMD_SSE2
static DWORD pack_colour(float r, float g, float b, float a)
{
    return (pack_channel(a) << 24) | (pack_channel(r) << 16) | (pack_channel(g) << 8) | pack_channel(b);
}
#endif

static void load_attribute(const struct xddm_attribute *attribute, unsigned int index, float *out)
{
    const BYTE *data = attribute->data + index * attribute->stride;
    const unsigned short *u16 = (const unsigned short *)data;
    const short *s16 = (const short *)data;
    unsigned int i;

    out[0] = out[1] = out[2] = 0.0f;
    out[3] = 1.0f;
    switch (attribute->format)
    {
        case WINED3DFMT_R32_FLOAT:
        case WINED3DFMT_R32G32_FLOAT:
        case WINED3DFMT_R32G32B32_FLOAT:
        case WINED3DFMT_R32G32B32A32_FLOAT:
            for (i = 0; i < attribute->components; ++i)
                out[i] = ((const float *)data)[i];
            break;

        case WINED3DFMT_B8G8R8A8_UNORM:
            for (i = 0; i < 4; ++i)
                out[i] = data[i == 3 ? 3 : 2 - i] / 255.0f;
            break;

        case WINED3DFMT_R8G8B8A8_UNORM:
            for (i = 0; i < 4; ++i)
                out[i] = data[i] / 255.0f;
            break;

        case WINED3DFMT_R8G8B8A8_UINT:
            for (i = 0; i < 4; ++i)
                out[i] = data[i];
            break;

        case WINED3DFMT_R16G16_SINT:
        case WINED3DFMT_R16G16B16A16_SINT:
            for (i = 0; i < attribute->components; ++i)
                out[i] = s16[i];
            break;

        case WINED3DFMT_R16G16_SNORM:
        case WINED3DFMT_R16G16B16A16_SNORM:
            for (i = 0; i < attribute->components; ++i)
                out[i] = max(s16[i] / 32767.0f, -1.0f);
            break;

        case WINED3DFMT_R16G16_UNORM:
        case WINED3DFMT_R16G16B16A16_UNORM:
            for (i = 0; i < attribute->components; ++i)
                out[i] = u16[i] / 65535.0f;
            break;

        case WINED3DFMT_R16G16_FLOAT:
        case WINED3DFMT_R16G16B16A16_FLOAT:
            for (i = 0; i < attribute->components; ++i)
                out[i] = float_16_to_32(&u16[i]);
            break;

        default:
            break;
    }
}

static DWORD load_colour(const struct xddm_attribute *attribute, unsigned int index, DWORD missing)
{
    float colour[4];

    if (!attribute->data)
        return missing;
    if (attribute->format == WINED3DFMT_B8G8R8A8_UNORM)
        return *(const DWORD *)(attribute->data + index * attribute->stride);
    load_attribute(attribute, index, colour);
    return pack_colour(colour[0], colour[1], colour[2], colour[3]);
}

static void normalise3(float *v)
{
    float square = dot3(v, v), scale;

    if (square > 0.0f)
    {
        scale = 1.0f / sqrtf(square);
        v[0] *= scale;
        v[1] *= scale;
        v[2] *= scale;
    }
}

static void add_transformed(float *out, const float *v, const struct wined3d_matrix *matrix,
        float weight, BOOL translate)
{
    const float source[4] = {v[0], v[1], v[2], translate ? 1.0f : 0.0f};
    float transformed[4];

    transform4(transformed, source, &matrix->_11);
    add_scaled4(out, transformed, weight);
}

static void light_vertex(const struct xddm_vertex_setup *setup, const float *position, const float *normal,
        float *ambient, float *diffuse, float *specular)
{
    const struct wined3d_ffp_vs_settings *settings = setup->settings;
    const struct wined3d_ffp_vs_constants *constants = setup->constants;
    unsigned int spots = settings->point_light_count, directions = spots + settings->spot_light_count;
    unsigned int parallels = directions + settings->directional_light_count;
    unsigned int count = parallels + settings->parallel_point_light_count, i, k;
    float eye[3] = {0.0f, 0.0f, 1.0f}, dir[3], spot[3], half[3];
    float attenuation, distance, square, angle, power = constants->material.power;
    const struct wined3d_light_constants *light;

    if (settings->localviewer)
    {
        memcpy(eye, position, sizeof(eye));
        normalise3(eye);
    }
    for (i = 0; i < count; ++i)
    {
        light = &constants->light.lights[i];
        attenuation = 1.0f;
        if (i < directions)
        {
            for (k = 0; k < 3; ++k)
                dir[k] = (&light->position.x)[k] - position[k];
            square = dot3(dir, dir);
            distance = sqrtf(square);
            if (setup->legacy_lighting)
            {
                distance = (light->range - distance) / light->range;
                if (!(distance > 0.0f))
                    continue;
                square = distance * distance;
            }
            else if (!(distance <= light->range))
            {
                continue;
            }
            attenuation = light->const_att + distance * light->linear_att + square * light->quad_att;
            if (!setup->legacy_lighting)
                attenuation = 1.0f / attenuation;
        }
        else
        {
            memcpy(dir, i < parallels ? &light->direction : &light->position, sizeof(dir));
        }
        normalise3(dir);
        if (i >= spots && i < directions)
        {
            memcpy(spot, &light->direction, sizeof(spot));
            normalise3(spot);
            angle = -dot3(dir, spot);
            if (angle <= light->cos_half_phi)
                continue;
            if (angle <= light->cos_half_theta)
                attenuation *= powf((angle - light->cos_half_phi)
                        / (light->cos_half_theta - light->cos_half_phi), light->falloff);
        }
        for (k = 0; k < 3; ++k)
            ambient[k] += (&light->ambient.r)[k] * attenuation;
        if (!settings->normal)
            continue;
        angle = dot3(dir, normal);
        if (!(angle > 0.0f))
            continue;
        for (k = 0; k < 3; ++k)
            diffuse[k] += (&light->diffuse.r)[k] * min(angle, 1.0f) * attenuation;
        if (!settings->specular_enable || (setup->legacy_lighting && !(power > 0.0f)))
            continue;
        for (k = 0; k < 3; ++k)
            half[k] = dir[k] - eye[k];
        normalise3(half);
        angle = dot3(normal, half);
        if (!(angle > 0.0f))
            continue;
        attenuation *= powf(angle, power);
        for (k = 0; k < 3; ++k)
            specular[k] += (&light->specular.r)[k] * attenuation;
    }
}

static const float *material_colour(unsigned int source, const struct wined3d_color *material,
        const float *diffuse, const float *specular)
{
    if (source == WINED3D_MCS_COLOR1)
        return diffuse;
    if (source == WINED3D_MCS_COLOR2)
        return specular;
    return &material->r;
}

static void light_colours(const struct xddm_vertex_state *state, unsigned int index, const float *position,
        const float *normal, DWORD *colours)
{
    const struct xddm_vertex_setup *setup = state->setup;
    const struct wined3d_ffp_vs_settings *settings = setup->settings;
    const struct wined3d_material *material = &setup->constants->material;
    float vertex_diffuse[4] = {1.0f, 1.0f, 1.0f, 1.0f}, vertex_specular[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float ambient[3], diffuse[3] = {0.0f, 0.0f, 0.0f}, specular[3] = {0.0f, 0.0f, 0.0f};
    const float *material_diffuse, *material_ambient, *material_specular, *material_emissive;

    if (state->attributes[WINED3D_FFP_DIFFUSE].data)
        load_attribute(&state->attributes[WINED3D_FFP_DIFFUSE], index, vertex_diffuse);
    if (state->attributes[WINED3D_FFP_SPECULAR].data)
        load_attribute(&state->attributes[WINED3D_FFP_SPECULAR], index, vertex_specular);
    material_diffuse = material_colour(settings->diffuse_source, &material->diffuse, vertex_diffuse, vertex_specular);
    material_ambient = material_colour(settings->ambient_source, &material->ambient, vertex_diffuse, vertex_specular);
    material_specular = material_colour(settings->specular_source, &material->specular, vertex_diffuse, vertex_specular);
    material_emissive = material_colour(settings->emissive_source, &material->emissive, vertex_diffuse, vertex_specular);

    memcpy(ambient, &setup->constants->light.ambient, sizeof(ambient));
    light_vertex(setup, position, normal, ambient, diffuse, specular);
    colours[0] = pack_colour(
            material_ambient[0] * ambient[0] + material_diffuse[0] * diffuse[0] + material_emissive[0],
            material_ambient[1] * ambient[1] + material_diffuse[1] * diffuse[1] + material_emissive[1],
            material_ambient[2] * ambient[2] + material_diffuse[2] * diffuse[2] + material_emissive[2],
            material_diffuse[3]);
    if (settings->specular_enable)
        colours[1] = (colours[1] & 0xff000000) | pack_colour(material_specular[0] * specular[0],
                material_specular[1] * specular[1], material_specular[2] * specular[2], 0.0f);
}

static DWORD fog_alpha(const struct xddm_vertex_setup *setup, float distance)
{
    const struct wined3d_ffp_fog_constants *fog = setup->fog;
    float factor;

    if (setup->fog_function == WINED3D_FFP_PS_FOG_LINEAR)
        factor = (fog->end - distance) * fog->scale;
    else if (setup->fog_function == WINED3D_FFP_PS_FOG_EXP)
        factor = expf(-fog->density * distance);
    else
        factor = expf(-fog->density * fog->density * distance * distance);
    return pack_channel(factor) << 24;
}

static void generate_coordinates(unsigned int mode, const float *position, const float *normal, float *out)
{
    float eye[3], scale;
    unsigned int i;

    out[3] = 1.0f;
    if (mode == WINED3DTSS_TCI_CAMERASPACENORMAL)
    {
        memcpy(out, normal, 3 * sizeof(*out));
        return;
    }
    if (mode == WINED3DTSS_TCI_CAMERASPACEPOSITION)
    {
        memcpy(out, position, 3 * sizeof(*out));
        return;
    }
    memcpy(eye, position, sizeof(eye));
    normalise3(eye);
    scale = 2.0f * dot3(eye, normal);
    for (i = 0; i < 3; ++i)
        out[i] = eye[i] - scale * normal[i];
    if (mode == WINED3DTSS_TCI_SPHEREMAP)
    {
        out[2] -= 1.0f;
        scale = 2.0f * sqrtf(dot3(out, out));
        scale = scale > 0.0f ? 1.0f / scale : 0.0f;
        out[0] = out[0] * scale + 0.5f;
        out[1] = out[1] * scale + 0.5f;
        out[2] = 0.0f;
    }
}

static float *write_texture(const struct xddm_vertex_texture *texture, float *value, float *out)
{
    unsigned int i;
    float scale;

    if (texture->projection == XDDM_PROJECTION_DIVIDE && value[texture->divisor] != 0.0f)
    {
        scale = 1.0f / value[texture->divisor];
        for (i = 0; i < texture->components; ++i)
            value[i] *= scale;
    }
    for (i = 0; i < texture->components; ++i)
        *out++ = value[i];
    if (texture->projection == XDDM_PROJECTION_EMIT)
        *out++ = value[texture->divisor];
    return out;
}

static void write_textures(const struct xddm_vertex_state *state, unsigned int index, const float *position,
        const float *normal, float *out)
{
    const struct xddm_vertex_setup *setup = state->setup;
    const struct xddm_vertex_texture *texture;
    const struct xddm_attribute *attribute;
    float source[4], transformed[4], *value;
    unsigned int i, mode, set;

    for (i = 0; i < setup->texture_count; ++i)
    {
        texture = &setup->textures[i];
        mode = setup->settings->texgen[texture->stage] & 0xffff0000;
        set = setup->settings->texgen[texture->stage] & 0xffff;
        value = source;
        if (mode != WINED3DTSS_TCI_PASSTHRU)
        {
            generate_coordinates(mode, position, normal, source);
        }
        else if (set < WINED3D_MAX_FFP_TEXTURES && state->attributes[WINED3D_FFP_TEXCOORD0 + set].data)
        {
            attribute = &state->attributes[WINED3D_FFP_TEXCOORD0 + set];
            if (attribute->format == WINED3DFMT_R32G32_FLOAT)
            {
                memcpy(source, attribute->data + index * attribute->stride, 2 * sizeof(float));
                source[2] = 0.0f;
                source[3] = 1.0f;
            }
            else
            {
                load_attribute(attribute, index, source);
            }
        }
        else
        {
            source[0] = source[1] = source[2] = 0.0f;
            source[3] = 1.0f;
        }
        if (!setup->settings->transformed && !state->texture_identity[i])
        {
            transform4(transformed, source, &setup->constants->texture_matrices[texture->stage]._11);
            value = transformed;
        }
        out = write_texture(texture, value, out);
    }
}

static DWORD screen_code(const struct xddm_vertex_setup *setup, float x, float y)
{
    const struct wined3d_viewport *viewport = &setup->viewport;
    DWORD code = 0;

    if (!(x >= setup->guard_band[0]))
        code |= XDDM_CLIP_LEFT;
    if (!(x <= setup->guard_band[2]))
        code |= XDDM_CLIP_RIGHT;
    if (!(y >= setup->guard_band[1]))
        code |= XDDM_CLIP_TOP;
    if (!(y <= setup->guard_band[3]))
        code |= XDDM_CLIP_BOTTOM;
    if (!(x >= viewport->x))
        code |= XDDM_CLIP_LEFT << XDDM_REJECT_SHIFT;
    if (!(x <= viewport->x + viewport->width))
        code |= XDDM_CLIP_RIGHT << XDDM_REJECT_SHIFT;
    if (!(y >= viewport->y))
        code |= XDDM_CLIP_TOP << XDDM_REJECT_SHIFT;
    if (!(y <= viewport->y + viewport->height))
        code |= XDDM_CLIP_BOTTOM << XDDM_REJECT_SHIFT;
    if (!isfinite(x + y))
        code |= XDDM_CLIP_INVALID;
    return code;
}

static DWORD clip_code(const struct xddm_vertex_state *state, struct xddm_clip_vertex *vertex, const float *position)
{
    const float *p = vertex->position, *limits = state->limits;
    const struct xddm_vertex_setup *setup = state->setup;
    DWORD code = 0, reject = 0, mask;
    unsigned int i;

    if (!(p[0] >= -p[3]))
        reject |= XDDM_CLIP_LEFT;
    if (!(p[0] <= p[3]))
        reject |= XDDM_CLIP_RIGHT;
    if (!(p[1] <= p[3]))
        reject |= XDDM_CLIP_TOP;
    if (!(p[1] >= -p[3]))
        reject |= XDDM_CLIP_BOTTOM;
    if (!(p[2] >= 0.0f))
        code |= XDDM_CLIP_NEAR;
    if (!(p[2] <= p[3]))
        code |= XDDM_CLIP_FAR;
    if (!(p[3] >= XDDM_MIN_W))
        code |= XDDM_CLIP_W;
    for (i = 0, mask = setup->clip_planes; mask && i < XDDM_CLIP_PLANES; ++i, mask >>= 1)
    {
        if (!(mask & 1))
            continue;
        vertex->planes[i] = dot3(&setup->constants->clip_planes[i].x, position)
                + setup->constants->clip_planes[i].w * position[3];
        if (!(vertex->planes[i] >= 0.0f))
            code |= XDDM_CLIP_USER << i;
    }
    reject |= code;
    if (!(p[0] >= limits[0] * p[3]))
        code |= XDDM_CLIP_LEFT;
    if (!(p[0] <= limits[2] * p[3]))
        code |= XDDM_CLIP_RIGHT;
    if (!(p[1] <= limits[1] * p[3]))
        code |= XDDM_CLIP_TOP;
    if (!(p[1] >= limits[3] * p[3]))
        code |= XDDM_CLIP_BOTTOM;
    code |= reject << XDDM_REJECT_SHIFT;
    if (!isfinite(p[0] + p[1] + p[2] + p[3]))
        code |= XDDM_CLIP_INVALID;
    return code;
}

static void write_screen_position(const struct xddm_vertex_state *state, const float *clip, float *out)
{
    const struct wined3d_viewport *viewport = &state->setup->viewport;
    float rhw = 1.0f / clip[3];

    out[0] = clip[0] * rhw * state->x_scale + state->x_offset;
    out[1] = clip[1] * rhw * state->y_scale + state->y_offset;
    out[2] = state->transformed ? clip[2] * rhw : viewport->min_z + clip[2] * rhw * state->z_scale;
    out[3] = rhw;
}

static void read_screen_position(const struct xddm_vertex_state *state, const float *screen, float *clip)
{
    float w = 1.0f / screen[3];

    clip[0] = (screen[0] - state->x_offset) / state->x_scale * w;
    clip[1] = (screen[1] - state->y_offset) / state->y_scale * w;
    clip[2] = screen[2] * w;
    clip[3] = w;
}

static void place_vertex(const struct xddm_vertex_state *state, struct xddm_clip_vertex *clip,
        const float *position, float *out)
{
    clip->code = clip_code(state, clip, position);
    if (clip->code & (XDDM_CLIP_W | XDDM_CLIP_INVALID))
        memset(out, 0, 4 * sizeof(*out));
    else
        write_screen_position(state, clip->position, out);
}

static void write_point_size(const struct xddm_vertex_state *state, unsigned int index, const float *position, float *out)
{
    const struct wined3d_ffp_vs_constants *constants = state->setup->constants;
    float size[4], square, scale;

    if (state->attributes[WINED3D_FFP_PSIZE].data)
        load_attribute(&state->attributes[WINED3D_FFP_PSIZE], index, size);
    else
        size[0] = constants->point.size;
    if (position)
    {
        square = dot3(position, position);
        scale = constants->point.scale_const + constants->point.scale_linear * sqrtf(square)
                + constants->point.scale_quad * square;
        if (scale > 0.0f)
            size[0] /= sqrtf(scale);
    }
    out[4] = max(min(size[0], constants->point_clamp.max), constants->point_clamp.min);
}

static void shade_vertex(const struct xddm_vertex_state *state, unsigned int index, float *out,
        struct xddm_clip_vertex *clip)
{
    const struct xddm_vertex_setup *setup = state->setup;
    struct xddm_program_run *run = state->run;
    DWORD *colours = (DWORD *)(out + state->colours), inputs;
    const float *colour, *position = run->outputs[XDDM_OUTPUT_POSITION];
    unsigned int i;

    for (i = 0, inputs = state->inputs; inputs; ++i, inputs >>= 1)
        if (inputs & 1)
            load_attribute(&state->attributes[i], index, run->inputs[i]);
    xddm_program_execute(setup->program, run);
    memcpy(clip->position, position, sizeof(clip->position));
    place_vertex(state, clip, position, out);
    if (state->point_size)
        out[4] = run->outputs[XDDM_OUTPUT_POINT_SIZE][0];
    colour = run->outputs[XDDM_OUTPUT_DIFFUSE];
    colours[0] = pack_colour(colour[0], colour[1], colour[2], colour[3]);
    colour = run->outputs[XDDM_OUTPUT_SPECULAR];
    colours[1] = pack_colour(colour[0], colour[1], colour[2],
            setup->shaded_fog ? run->outputs[XDDM_OUTPUT_FOG][0] : colour[3]);
    if (setup->fog_function != WINED3D_FFP_PS_FOG_OFF)
        colours[1] = (colours[1] & 0xffffff) | fog_alpha(setup, position[setup->settings->ortho_fog ? 2 : 3]);
    out += state->colours + 2;
    for (i = 0; i < setup->texture_count; ++i)
        out = write_texture(&setup->textures[i], run->outputs[XDDM_OUTPUT_TEXTURE + setup->textures[i].stage], out);
}

static void process_vertex(const struct xddm_vertex_state *state, unsigned int index, float *out,
        struct xddm_clip_vertex *clip)
{
    const struct xddm_vertex_setup *setup = state->setup;
    const struct wined3d_ffp_vs_settings *settings = setup->settings;
    const struct wined3d_ffp_vs_constants *constants = setup->constants;
    float input[4], view[4], normal[4] = {0.0f, 0.0f, 0.0f, 0.0f}, weights[4], object_normal[4], depth, scale;
    DWORD *colours = (DWORD *)(out + state->colours);
    unsigned int i;

    load_attribute(&state->attributes[WINED3D_FFP_POSITION], index, input);
    colours[0] = load_colour(&state->attributes[WINED3D_FFP_DIFFUSE], index, 0xffffffff);
    colours[1] = load_colour(&state->attributes[WINED3D_FFP_SPECULAR], index, 0);

    if (settings->transformed)
    {
        out[0] = input[0];
        out[1] = input[1];
        out[2] = input[2] > 0.0f ? min(input[2], 1.0f) : 0.0f;
        out[3] = input[3] > 0.0f ? input[3] : 1.0f;
        clip->code = screen_code(setup, input[0], input[1]);
        if (setup->fog_function != WINED3D_FFP_PS_FOG_OFF && settings->fog_mode == WINED3D_FFP_VS_FOG_DEPTH)
            colours[1] = (colours[1] & 0xffffff) | fog_alpha(setup, settings->ortho_fog ? input[2] : 1.0f / out[3]);
        if (state->point_size)
            write_point_size(state, index, NULL, out);
        write_textures(state, index, input, normal, out + state->colours + 2);
        return;
    }

    input[3] = 1.0f;
    if (state->generates_normal)
        load_attribute(&state->attributes[WINED3D_FFP_NORMAL], index, object_normal);
    if (!settings->vertexblends)
    {
        transform4(view, input, &constants->modelview.not_blended.modelview_matrix._11);
        if (state->generates_normal)
            add_transformed(normal, object_normal, &constants->modelview.not_blended.normal_matrix, 1.0f, FALSE);
    }
    else
    {
        if (state->attributes[WINED3D_FFP_BLENDWEIGHT].data)
            load_attribute(&state->attributes[WINED3D_FFP_BLENDWEIGHT], index, weights);
        else
            memset(weights, 0, sizeof(weights));
        memset(view, 0, sizeof(view));
        for (i = 0, scale = 1.0f; i < settings->vertexblends; ++i)
            scale -= weights[i];
        weights[settings->vertexblends] = scale;
        for (i = 0; i <= settings->vertexblends; ++i)
        {
            add_transformed(view, input, &constants->modelview.modelview_matrices[i], weights[i], TRUE);
            if (state->generates_normal)
                add_transformed(normal, object_normal, &constants->modelview.modelview_matrices[i], weights[i], FALSE);
        }
    }
    if (settings->normalize)
        normalise3(normal);
    transform4(clip->position, view, &constants->projection_matrix._11);
    depth = fabsf(view[2]);
    if (view[3] != 1.0f && view[3] != 0.0f)
    {
        scale = 1.0f / view[3];
        for (i = 0; i < 3; ++i)
            view[i] *= scale;
    }
    view[3] = 1.0f;
    place_vertex(state, clip, view, out);

    if (settings->lighting)
        light_colours(state, index, view, normal, colours);
    if (setup->fog_function != WINED3D_FFP_PS_FOG_OFF && settings->fog_mode >= WINED3D_FFP_VS_FOG_DEPTH)
    {
        if (settings->fog_mode == WINED3D_FFP_VS_FOG_RANGE)
            depth = sqrtf(dot3(view, view));
        else if (settings->ortho_fog)
            depth = clip->position[2];
        else if (settings->pixel_fog)
            depth = clip->position[3];
        colours[1] = (colours[1] & 0xffffff) | fog_alpha(setup, depth);
    }
    if (state->point_size)
        write_point_size(state, index, view, out);
    write_textures(state, index, view, normal, out + state->colours + 2);
}

static void gather_vertex(const struct xddm_vertex_state *state, unsigned int index, float *out)
{
    const struct xddm_attribute *attribute;
    float value[4];
    unsigned int i;

    for (i = 0; i < WINED3D_FFP_ATTRIBS_COUNT; ++i)
    {
        attribute = &state->attributes[i];
        if (!attribute->data)
            continue;
        if (i == WINED3D_FFP_DIFFUSE || i == WINED3D_FFP_SPECULAR)
        {
            *(DWORD *)out++ = load_colour(attribute, index, 0);
            continue;
        }
        load_attribute(attribute, index, value);
        memcpy(out, value, attribute->components * sizeof(*out));
        out += attribute->components;
    }
}

static DWORD texture_format(unsigned int index, unsigned int components)
{
    static const DWORD formats[] = {0, WINED3DFVF_TEXTUREFORMAT1, WINED3DFVF_TEXTUREFORMAT2,
            WINED3DFVF_TEXTUREFORMAT3, WINED3DFVF_TEXTUREFORMAT4};

    return formats[components] << (index * 2 + 16);
}

#ifndef XDDM_HOT_ONLY
static const struct xddm_element_type
{
    enum wined3d_format_id format;
    BYTE type, size;
    WORD caps;
}
element_types[] =
{
    { WINED3DFMT_R32_FLOAT, D3DDECLTYPE_FLOAT1, 4, 0 },
    { WINED3DFMT_R32G32_FLOAT, D3DDECLTYPE_FLOAT2, 8, 0 },
    { WINED3DFMT_R32G32B32_FLOAT, D3DDECLTYPE_FLOAT3, 12, 0 },
    { WINED3DFMT_R32G32B32A32_FLOAT, D3DDECLTYPE_FLOAT4, 16, 0 },
    { WINED3DFMT_B8G8R8A8_UNORM, D3DDECLTYPE_D3DCOLOR, 4, 0 },
    { WINED3DFMT_R16G16_SINT, D3DDECLTYPE_SHORT2, 4, 0 },
    { WINED3DFMT_R16G16B16A16_SINT, D3DDECLTYPE_SHORT4, 8, 0 },
    { WINED3DFMT_R8G8B8A8_UINT, D3DDECLTYPE_UBYTE4, 4, D3DDTCAPS_UBYTE4 },
    { WINED3DFMT_R8G8B8A8_UNORM, D3DDECLTYPE_UBYTE4N, 4, D3DDTCAPS_UBYTE4N },
    { WINED3DFMT_R16G16_SNORM, D3DDECLTYPE_SHORT2N, 4, D3DDTCAPS_SHORT2N },
    { WINED3DFMT_R16G16B16A16_SNORM, D3DDECLTYPE_SHORT4N, 8, D3DDTCAPS_SHORT4N },
    { WINED3DFMT_R16G16_UNORM, D3DDECLTYPE_USHORT2N, 4, D3DDTCAPS_USHORT2N },
    { WINED3DFMT_R16G16B16A16_UNORM, D3DDECLTYPE_USHORT4N, 8, D3DDTCAPS_USHORT4N },
    { WINED3DFMT_R16G16_FLOAT, D3DDECLTYPE_FLOAT16_2, 4, D3DDTCAPS_FLOAT16_2 },
    { WINED3DFMT_R16G16B16A16_FLOAT, D3DDECLTYPE_FLOAT16_4, 8, D3DDTCAPS_FLOAT16_4 },
};

static const struct xddm_element_type *find_element_type(enum wined3d_format_id format, DWORD type_caps)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(element_types); ++i)
    {
        if (element_types[i].format == format && !(element_types[i].caps & ~type_caps))
            return &element_types[i];
    }
    return NULL;
}

BOOL xddm_vertex_layout_init(struct xddm_vertex_layout *layout, const struct xddm_program *program,
        const struct wined3d_stream_info *stream_info, DWORD type_caps)
{
    DWORD inputs = xddm_program_inputs(program) & stream_info->use_map;
    const struct xddm_element_type *type;
    D3DVERTEXELEMENT9 *element;
    unsigned int i;

    memset(layout, 0, sizeof(*layout));
    for (i = 0; i < XDDM_PROGRAM_INPUTS; ++i)
    {
        if (!(inputs & (1u << i)))
            continue;
        element = &layout->elements[layout->count];
        if (!xddm_program_semantic(program, i, &element->Usage, &element->UsageIndex))
            return FALSE;
        element->Offset = layout->stride;
        element->Type = D3DDECLTYPE_FLOAT4;
        if ((type = find_element_type(stream_info->elements[i].format->id, type_caps)))
        {
            element->Type = type->type;
            layout->sizes[layout->count] = type->size;
        }
        layout->stride += type ? type->size : 4 * sizeof(float);
        layout->inputs[layout->count++] = i;
    }
    return layout->count != 0;
}

static BOOL fixed_element(unsigned int input, D3DVERTEXELEMENT9 *element)
{
    static const struct
    {
        BYTE usage, first, last;
    }
    fixed[] =
    {
        { D3DDECLUSAGE_POSITION, D3DDECLTYPE_FLOAT3, D3DDECLTYPE_FLOAT3 },
        { D3DDECLUSAGE_BLENDWEIGHT, D3DDECLTYPE_FLOAT1, D3DDECLTYPE_FLOAT4 },
        { 0, 1, 0 },
        { D3DDECLUSAGE_NORMAL, D3DDECLTYPE_FLOAT3, D3DDECLTYPE_FLOAT3 },
        { D3DDECLUSAGE_PSIZE, D3DDECLTYPE_FLOAT1, D3DDECLTYPE_FLOAT1 },
        { D3DDECLUSAGE_COLOR, D3DDECLTYPE_D3DCOLOR, D3DDECLTYPE_D3DCOLOR },
        { D3DDECLUSAGE_COLOR, D3DDECLTYPE_D3DCOLOR, D3DDECLTYPE_D3DCOLOR },
        { D3DDECLUSAGE_TEXCOORD, D3DDECLTYPE_FLOAT1, D3DDECLTYPE_FLOAT4 },
    };
    unsigned int index = min(input, WINED3D_FFP_TEXCOORD0);

    element->Usage = fixed[index].usage;
    element->UsageIndex = input == WINED3D_FFP_SPECULAR ? 1 : input - index;
    return element->Type >= fixed[index].first && element->Type <= fixed[index].last;
}

static DWORD fixed_format(const struct xddm_vertex_layout *layout)
{
    static const DWORD formats[] = {WINED3DFVF_XYZ, 0, 0, WINED3DFVF_NORMAL, WINED3DFVF_PSIZE, WINED3DFVF_DIFFUSE,
            WINED3DFVF_SPECULAR};
    unsigned int i, input, offset = 0, textures = 0;
    DWORD fvf = 0;

    for (i = 0; i < layout->count; ++i)
    {
        input = layout->inputs[i];
        if (layout->elements[i].Stream || layout->elements[i].Offset != offset || (i && input <= layout->inputs[i - 1]))
            return 0;
        offset += layout->sizes[i];
        if (input == WINED3D_FFP_BLENDWEIGHT)
            fvf = WINED3DFVF_XYZB1 + 2 * layout->elements[i].Type;
        else if (input < WINED3D_FFP_TEXCOORD0)
            fvf |= formats[input];
        else if (input != WINED3D_FFP_TEXCOORD0 + textures)
            return 0;
        else
            fvf |= texture_format(textures++, layout->elements[i].Type + 1);
    }
    return fvf | (textures << WINED3DFVF_TEXCOUNT_SHIFT);
}

static void sort_layout(struct xddm_vertex_layout *layout)
{
    D3DVERTEXELEMENT9 *elements = layout->elements, element;
    BYTE input, size;
    unsigned int i, k;

    for (i = 1; i < layout->count; ++i)
    {
        element = elements[i];
        input = layout->inputs[i];
        size = layout->sizes[i];
        for (k = i; k && (elements[k - 1].Stream > element.Stream
                || (elements[k - 1].Stream == element.Stream && elements[k - 1].Offset > element.Offset)); --k)
        {
            elements[k] = elements[k - 1];
            layout->inputs[k] = layout->inputs[k - 1];
            layout->sizes[k] = layout->sizes[k - 1];
        }
        elements[k] = element;
        layout->inputs[k] = input;
        layout->sizes[k] = size;
    }
}

BOOL xddm_vertex_layout_direct(struct xddm_vertex_layout *layout, const struct xddm_program *program,
        const struct wined3d_stream_info *stream_info, const struct wined3d_stream_state *streams, DWORD type_caps,
        BOOL point_size)
{
    unsigned int inputs = stream_info->use_map & (program ? xddm_program_inputs(program) : (1u << WINED3D_FFP_ATTRIBS_COUNT) - 1);
    const struct wined3d_stream_info_element *source;
    const struct wined3d_stream_state *stream;
    const struct xddm_element_type *type;
    D3DVERTEXELEMENT9 *element;
    unsigned int i;

    memset(layout, 0, sizeof(*layout));
    if (!program)
    {
        if (!(inputs & (1u << WINED3D_FFP_POSITION)))
            return FALSE;
        inputs &= ~(1u << WINED3D_FFP_BLENDINDICES);
        if (!point_size)
            inputs &= ~(1u << WINED3D_FFP_PSIZE);
    }
    while (inputs)
    {
        i = wined3d_bit_scan(&inputs);
        source = &stream_info->elements[i];
        stream = &streams[source->stream_idx];
        element = &layout->elements[layout->count];
        if (!(type = find_element_type(source->format->id, type_caps)))
            return FALSE;
        element->Type = type->type;
        element->Stream = source->stream_idx;
        element->Offset = source->data.addr - (const BYTE *)stream->buffer->resource.heap_memory - stream->offset;
        if (element->Offset % sizeof(DWORD) || !(program ? xddm_program_semantic(program, i, &element->Usage, &element->UsageIndex)
                : fixed_element(i, element)))
            return FALSE;
        layout->sizes[layout->count] = type->size;
        layout->inputs[layout->count++] = i;
    }
    sort_layout(layout);
    if (!program)
        layout->handle = fixed_format(layout);
    return layout->count != 0;
}

static BOOL add_token(DWORD *tokens, unsigned int capacity, unsigned int *count, DWORD token)
{
    if (*count == capacity)
        return FALSE;
    tokens[(*count)++] = token;
    return TRUE;
}

unsigned int xddm_vertex_layout_tokens(const struct xddm_vertex_layout *layout, DWORD *tokens, unsigned int capacity)
{
    static const BYTE sizes[] = {4, 8, 12, 16, 4, 4, 4, 8};
    const D3DVERTEXELEMENT9 *element;
    unsigned int count = 0, offset = 0, i, skip;

    for (i = 0; i < layout->count; ++i)
    {
        element = &layout->elements[i];
        if (element->Type >= ARRAY_SIZE(sizes) || element->Offset % sizeof(DWORD))
            return 0;
        if (!i || element->Stream != element[-1].Stream)
        {
            offset = 0;
            if (!add_token(tokens, capacity, &count, LAYOUT_STREAM | element->Stream))
                return 0;
        }
        if (element->Offset < offset)
            return 0;
        for (; offset < element->Offset; offset += skip * sizeof(DWORD))
        {
            skip = min((element->Offset - offset) / sizeof(DWORD), LAYOUT_MAX_SKIP);
            if (!add_token(tokens, capacity, &count, LAYOUT_SKIP | (skip << LAYOUT_TYPE_SHIFT)))
                return 0;
        }
        if (!add_token(tokens, capacity, &count, LAYOUT_REGISTER | (element->Type << LAYOUT_TYPE_SHIFT) | layout->inputs[i]))
            return 0;
        offset += sizes[element->Type];
    }
    return add_token(tokens, capacity, &count, LAYOUT_END) ? count : 0;
}
#endif

static void pack_vertex(const struct xddm_vertex_state *state, unsigned int index, BYTE *out)
{
    const struct xddm_vertex_layout *layout = state->setup->layout;
    const struct xddm_attribute *attribute;
    unsigned int i, size;
    float value[4];

    for (i = 0; i < layout->count; ++i)
    {
        attribute = &state->attributes[layout->inputs[i]];
        if ((size = layout->sizes[i]))
        {
            memcpy(out, attribute->data + index * attribute->stride, size);
        }
        else
        {
            load_attribute(attribute, index, value);
            memcpy(out, value, size = sizeof(value));
        }
        out += size;
    }
}

static void setup_hardware_format(struct xddm_vertex_state *state)
{
    const struct wined3d_ffp_vs_settings *settings = state->setup->settings;
    struct xddm_attribute *attributes = state->attributes;
    unsigned int i, last = 0;

    attributes[WINED3D_FFP_BLENDINDICES].data = NULL;
    if (!state->point_size)
        attributes[WINED3D_FFP_PSIZE].data = NULL;
    attributes[WINED3D_FFP_POSITION].components = settings->transformed ? 4 : 3;
    state->fvf = settings->transformed ? WINED3DFVF_XYZRHW : WINED3DFVF_XYZ;
    if (settings->vertexblends && attributes[WINED3D_FFP_BLENDWEIGHT].data)
    {
        attributes[WINED3D_FFP_BLENDWEIGHT].components = settings->vertexblends;
        state->fvf = WINED3DFVF_XYZB1 + 2 * (settings->vertexblends - 1);
    }
    else
    {
        attributes[WINED3D_FFP_BLENDWEIGHT].data = NULL;
    }
    if (attributes[WINED3D_FFP_NORMAL].data)
    {
        attributes[WINED3D_FFP_NORMAL].components = 3;
        state->fvf |= WINED3DFVF_NORMAL;
    }
    if (attributes[WINED3D_FFP_PSIZE].data)
    {
        attributes[WINED3D_FFP_PSIZE].components = 1;
        state->fvf |= WINED3DFVF_PSIZE;
    }
    if (attributes[WINED3D_FFP_DIFFUSE].data)
    {
        attributes[WINED3D_FFP_DIFFUSE].components = 1;
        state->fvf |= WINED3DFVF_DIFFUSE;
    }
    if (attributes[WINED3D_FFP_SPECULAR].data)
    {
        attributes[WINED3D_FFP_SPECULAR].components = 1;
        state->fvf |= WINED3DFVF_SPECULAR;
    }
    for (i = 0; i < WINED3D_MAX_FFP_TEXTURES; ++i)
        if (attributes[WINED3D_FFP_TEXCOORD0 + i].data)
            last = i + 1;
    for (i = 0; i < last; ++i)
    {
        if (!attributes[WINED3D_FFP_TEXCOORD0 + i].data)
        {
            attributes[WINED3D_FFP_TEXCOORD0 + i] = attributes[WINED3D_FFP_TEXCOORD0 + last - 1];
            attributes[WINED3D_FFP_TEXCOORD0 + i].components = 1;
        }
        state->fvf |= texture_format(i, attributes[WINED3D_FFP_TEXCOORD0 + i].components);
    }
    state->fvf |= last << WINED3DFVF_TEXCOUNT_SHIFT;
    for (i = 0; i < WINED3D_FFP_ATTRIBS_COUNT; ++i)
        if (attributes[i].data)
            state->stride += attributes[i].components * sizeof(float);
}

static void setup_program(struct xddm_vertex_state *state)
{
    const struct xddm_vertex_setup *setup = state->setup;
    unsigned int i;

    state->run->constants = setup->float_constants;
    state->run->integers = setup->integer_constants;
    state->run->booleans = setup->boolean_constants;
    state->run->textures = setup->vertex_textures;
    for (i = 0; i < XDDM_PROGRAM_INPUTS; ++i)
    {
        memset(state->run->inputs[i], 0, sizeof(state->run->inputs[i]));
        state->run->inputs[i][3] = 1.0f;
        if (state->attributes[i].data && (xddm_program_inputs(setup->program) & (1u << i)))
            state->inputs |= 1u << i;
    }
}

static void setup_state(struct xddm_vertex_state *state, const struct xddm_vertex_setup *setup,
        struct xddm_program_run *run, BOOL points)
{
    static const struct wined3d_matrix identity =
    {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    const struct wined3d_viewport *viewport = &setup->viewport;
    const struct wined3d_stream_info_element *element;
    const struct xddm_vertex_texture *texture;
    const float *matrix;
    unsigned int i, row, column, components;

    memset(state, 0, sizeof(*state));
    state->setup = setup;
    state->run = run;
    state->transformed = setup->settings->transformed && !setup->program;
    state->point_size = points && setup->point_size;
    state->colours = state->point_size ? 5 : 4;
    for (i = 0; i < (setup->program || setup->layout ? XDDM_PROGRAM_INPUTS : WINED3D_FFP_ATTRIBS_COUNT); ++i)
    {
        element = &setup->stream_info->elements[i];
        if (!(setup->stream_info->use_map & (1u << i)))
            continue;
        state->attributes[i].data = element->data.addr;
        state->attributes[i].stride = element->stride;
        state->attributes[i].format = element->format->id;
        state->attributes[i].components = min(element->format->component_count, 4);
        if (element->instanced)
        {
            state->attributes[i].stride = 0;
            if (element->divisor)
                state->attributes[i].data += setup->instance / element->divisor * element->stride;
        }
    }
    if (setup->layout)
    {
        assert(setup->hardware);
        state->fvf = setup->layout->handle;
        state->stride = setup->layout->stride;
        return;
    }
    if (setup->hardware)
    {
        setup_hardware_format(state);
        return;
    }

    state->x_scale = viewport->width * 0.5f;
    state->x_offset = viewport->x + state->x_scale;
    state->y_scale = viewport->height * -0.5f;
    state->y_offset = viewport->y - state->y_scale;
    state->z_scale = viewport->max_z - viewport->min_z;
    for (i = 0; i < 4; ++i)
        state->limits[i] = (setup->guard_band[i] - (i & 1 ? state->y_offset : state->x_offset))
                / (i & 1 ? state->y_scale : state->x_scale);
    if (setup->program)
        setup_program(state);
    else
        state->generates_normal = setup->settings->normal && state->attributes[WINED3D_FFP_NORMAL].data;

    state->fvf = WINED3DFVF_XYZRHW | WINED3DFVF_DIFFUSE | WINED3DFVF_SPECULAR
            | (state->point_size ? WINED3DFVF_PSIZE : 0) | (setup->texture_count << WINED3DFVF_TEXCOUNT_SHIFT);
    state->stride = (state->colours + 2) * sizeof(float);
    for (i = 0; i < setup->texture_count; ++i)
    {
        texture = &setup->textures[i];
        components = texture->components + (texture->projection == XDDM_PROJECTION_EMIT);
        state->fvf |= texture_format(i, components);
        state->stride += components * sizeof(float);
        matrix = &setup->constants->texture_matrices[texture->stage]._11;
        state->texture_identity[i] = TRUE;
        for (column = 0; column < 4; ++column)
        {
            if (column >= texture->components && (texture->projection == XDDM_PROJECTION_NONE || column != texture->divisor))
                continue;
            for (row = 0; row < 4; ++row)
                if (matrix[row * 4 + column] != (&identity._11)[row * 4 + column])
                    state->texture_identity[i] = FALSE;
        }
    }
}

static unsigned int source_index(const void *indices, unsigned int index_size, unsigned int position, int base_vertex)
{
    if (!index_size)
        return position + base_vertex;
    if (index_size == sizeof(WORD))
        return ((const WORD *)indices)[position] + base_vertex;
    return ((const DWORD *)indices)[position] + base_vertex;
}

static unsigned int primitive_corners(enum xddm_primitive primitive, unsigned int index, unsigned int *corners)
{
    switch (primitive)
    {
        case XDDM_POINT_LIST:
            corners[0] = index;
            return 1;
        case XDDM_LINE_LIST:
            corners[0] = 2 * index;
            corners[1] = 2 * index + 1;
            return 2;
        case XDDM_LINE_STRIP:
            corners[0] = index;
            corners[1] = index + 1;
            return 2;
        case XDDM_TRIANGLE_LIST:
            corners[0] = 3 * index;
            corners[1] = 3 * index + 1;
            corners[2] = 3 * index + 2;
            return 3;
        case XDDM_TRIANGLE_STRIP:
            corners[0] = index;
            corners[1] = index + 1 + (index & 1);
            corners[2] = index + 2 - (index & 1);
            return 3;
        case XDDM_TRIANGLE_FAN:
        default:
            corners[0] = index + 1;
            corners[1] = index + 2;
            corners[2] = 0;
            return 3;
    }
}

static float plane_distance(const struct xddm_vertex_state *state, const struct xddm_clip_vertex *vertex,
        unsigned int plane)
{
    const float *p = vertex->position, *limits = state->limits;

    switch (1u << plane)
    {
        case XDDM_CLIP_LEFT: return p[0] - limits[0] * p[3];
        case XDDM_CLIP_RIGHT: return limits[2] * p[3] - p[0];
        case XDDM_CLIP_TOP: return limits[1] * p[3] - p[1];
        case XDDM_CLIP_BOTTOM: return p[1] - limits[3] * p[3];
        case XDDM_CLIP_NEAR: return p[2];
        case XDDM_CLIP_FAR: return p[3] - p[2];
        case XDDM_CLIP_W: return p[3] - XDDM_MIN_W;
        default: return vertex->planes[plane - 7];
    }
}

static DWORD blend_colours(DWORD a, DWORD b, float t)
{
    DWORD result = 0;
    unsigned int shift;

    for (shift = 0; shift < 32; shift += 8)
    {
        float from = (a >> shift) & 0xff, to = (b >> shift) & 0xff;

        result |= (DWORD)(from + (to - from) * t + 0.5f) << shift;
    }
    return result;
}

static void cut_edge(const struct xddm_vertex_state *state, const struct xddm_work_vertex *inside,
        const struct xddm_work_vertex *outside, float t, struct xddm_work_vertex *out)
{
    const float *a = (const float *)inside->data, *b = (const float *)outside->data;
    const struct xddm_vertex_setup *setup = state->setup;
    const struct xddm_vertex_texture *texture;
    float *o = (float *)out->data, to;
    unsigned int i, k, offset = state->colours + 2;

    out->index = -1;
    for (i = 0; i < 4; ++i)
        out->clip.position[i] = inside->clip.position[i] + (outside->clip.position[i] - inside->clip.position[i]) * t;
    for (i = 0; i < XDDM_CLIP_PLANES; ++i)
        if (setup->clip_planes & (1u << i))
            out->clip.planes[i] = inside->clip.planes[i] + (outside->clip.planes[i] - inside->clip.planes[i]) * t;
    for (i = state->colours; i < state->colours + 2; ++i)
        ((DWORD *)o)[i] = blend_colours(((const DWORD *)a)[i], ((const DWORD *)b)[i], t);
    for (i = 0; i < setup->texture_count; ++i)
    {
        texture = &setup->textures[i];
        for (k = 0; k < texture->components + (texture->projection == XDDM_PROJECTION_EMIT); ++k, ++offset)
        {
            to = b[offset];
            if (texture->wrap & (1u << k))
            {
                if (to - a[offset] > 0.5f)
                    to -= 1.0f;
                else if (to - a[offset] < -0.5f)
                    to += 1.0f;
            }
            o[offset] = a[offset] + (to - a[offset]) * t;
        }
    }
}

static unsigned int clip_primitive(const struct xddm_vertex_state *state, struct xddm_work_vertex *pool,
        unsigned int corner_count, DWORD code, struct xddm_work_vertex **polygon)
{
    struct xddm_work_vertex *next[XDDM_POLYGON_VERTICES], *from, *to;
    unsigned int plane, i, count = corner_count, next_count, used = corner_count, edges;
    float from_distance, to_distance;

    for (i = 0; i < count; ++i)
        polygon[i] = &pool[i];
    for (plane = XDDM_CLIP_PLANE_COUNT; plane-- > 0 && count;)
    {
        if (!(code & (1u << plane)))
            continue;
        next_count = 0;
        edges = corner_count == 2 ? 1 : count;
        for (i = 0; i < edges; ++i)
        {
            from = polygon[i];
            to = polygon[(i + 1) % count];
            from_distance = plane_distance(state, &from->clip, plane);
            to_distance = plane_distance(state, &to->clip, plane);
            if (from_distance >= 0.0f && next_count < ARRAY_SIZE(next))
                next[next_count++] = from;
            if ((from_distance >= 0.0f) != (to_distance >= 0.0f)
                    && used < XDDM_POOL_VERTICES && next_count < ARRAY_SIZE(next))
            {
                if (from_distance >= 0.0f)
                    cut_edge(state, from, to, from_distance / (from_distance - to_distance), &pool[used]);
                else
                    cut_edge(state, to, from, to_distance / (to_distance - from_distance), &pool[used]);
                next[next_count++] = &pool[used++];
            }
            if (corner_count == 2 && to_distance >= 0.0f)
                next[next_count++] = to;
        }
        count = next_count;
        memcpy(polygon, next, count * sizeof(*polygon));
    }
    return count >= corner_count ? count : 0;
}

static void write_cut_vertex(const struct xddm_vertex_state *state, struct xddm_work_vertex *vertex)
{
    const float *guard_band = state->setup->guard_band;
    float *out = (float *)vertex->data;

    vertex->clip.position[3] = max(vertex->clip.position[3], XDDM_MIN_W);
    write_screen_position(state, vertex->clip.position, out);
    out[0] = min(max(out[0], guard_band[0]), guard_band[2]);
    out[1] = min(max(out[1], guard_band[1]), guard_band[3]);
    out[2] = min(max(out[2], 0.0f), 1.0f);
}

struct xddm_chunk
{
    enum xddm_primitive primitive;
    unsigned int count, corner_count, vertex_count;
    const unsigned int *corners;
};

static unsigned int chunk_corner(const struct xddm_chunk *chunk, unsigned int corner)
{
    return chunk->corners ? chunk->corners[corner] : corner;
}

static void draw_points(const struct xddm_vertex_pipe *pipe, const struct xddm_vertex_state *state,
        struct xddm_stream *stream, const struct xddm_chunk *chunk, BYTE *vertices)
{
    unsigned int i, count = 0;

    for (i = 0; i < chunk->count; ++i)
    {
        if (pipe->clip[i].code)
            continue;
        if (count != i)
            memcpy(vertices + count * state->stride, vertices + i * state->stride, state->stride);
        ++count;
    }
    xddm_stream_trim(stream, chunk->vertex_count - count);
    if (count)
        xddm_stream_draw(stream, XDDM_POINT_LIST, count, NULL);
}

static HRESULT draw_clipped(struct xddm_vertex_pipe *pipe, const struct xddm_vertex_state *state,
        struct xddm_stream *stream, const struct xddm_chunk *chunk, const BYTE *vertices, unsigned int index_limit)
{
    unsigned int primitive = 0, vertex_limit = xddm_stream_vertex_limit(stream, state->stride);
    unsigned int extra, used, index_count, index_reserve, clipped, count, corner, i, k;
    enum xddm_primitive list = chunk->corner_count == 2 ? XDDM_LINE_LIST : XDDM_TRIANGLE_LIST;
    struct xddm_work_vertex pool[XDDM_POOL_VERTICES], *polygon[XDDM_POLYGON_VERTICES];
    const BOOL flat = state->setup->flat;
    DWORD any, all, provoking[2];
    WORD output[XDDM_POLYGON_VERTICES];
    BYTE *target, *data;

    xddm_stream_trim(stream, chunk->vertex_count);
    while (primitive < chunk->count)
    {
        clipped = 0;
        for (i = primitive; i < chunk->count; ++i)
        {
            any = 0;
            all = ~0u;
            for (k = 0; k < chunk->corner_count; ++k)
            {
                corner = chunk_corner(chunk, i * chunk->corner_count + k);
                any |= pipe->clip[corner].code;
                all &= pipe->clip[corner].code;
            }
            clipped += !(all & ~XDDM_CLIP_MASK) && !(any & XDDM_CLIP_INVALID) && (any & XDDM_CLIP_MASK);
        }
        extra = min(clipped, vertex_limit) * XDDM_POLYGON_VERTICES;
        extra = min(extra, vertex_limit - chunk->vertex_count);
        index_reserve = min((chunk->count - primitive) * chunk->corner_count
                + min(clipped, index_limit) * 3 * XDDM_POLYGON_VERTICES, index_limit);
        if (!wined3d_array_reserve((void **)&pipe->indices, &pipe->index_capacity, index_reserve, sizeof(*pipe->indices)))
            return E_OUTOFMEMORY;
        if (!(target = xddm_stream_begin(stream, state->fvf, state->stride, chunk->vertex_count + extra, index_reserve)))
            return E_OUTOFMEMORY;
        if (target != vertices)
            memmove(target, vertices, chunk->vertex_count * state->stride);
        vertices = target;
        used = index_count = 0;

        for (; primitive < chunk->count; ++primitive)
        {
            any = 0;
            all = ~0u;
            for (k = 0; k < chunk->corner_count; ++k)
            {
                output[k] = chunk_corner(chunk, primitive * chunk->corner_count + k);
                any |= pipe->clip[output[k]].code;
                all &= pipe->clip[output[k]].code;
            }
            if ((all & ~XDDM_CLIP_MASK) || (any & XDDM_CLIP_INVALID))
                continue;
            count = chunk->corner_count;
            if (any & XDDM_CLIP_MASK)
            {
                if (extra - used < XDDM_POLYGON_VERTICES
                        || index_reserve - index_count < 3 * XDDM_POLYGON_VERTICES)
                    break;
                for (k = 0; k < count; ++k)
                {
                    pool[k].clip = pipe->clip[output[k]];
                    pool[k].index = output[k];
                    memcpy(pool[k].data, target + output[k] * state->stride, state->stride);
                    if (state->transformed)
                        read_screen_position(state, (const float *)pool[k].data, pool[k].clip.position);
                }
                memcpy(provoking, pool[0].data + state->colours * sizeof(float), sizeof(provoking));
                count = clip_primitive(state, pool, count, any & XDDM_CLIP_MASK, polygon);
                for (k = 0; k < count; ++k)
                {
                    if (polygon[k]->index >= 0 && !flat)
                    {
                        output[k] = polygon[k]->index;
                        continue;
                    }
                    if (polygon[k]->index < 0)
                        write_cut_vertex(state, polygon[k]);
                    if (flat)
                    {
                        DWORD *colours = (DWORD *)polygon[k]->data + state->colours;

                        colours[0] = provoking[0];
                        colours[1] = (colours[1] & 0xff000000) | (provoking[1] & 0xffffff);
                    }
                    data = target + (chunk->vertex_count + used) * state->stride;
                    memcpy(data, polygon[k]->data, state->stride);
                    output[k] = chunk->vertex_count + used++;
                }
                if (!count)
                    continue;
            }
            else if (index_reserve - index_count < count)
            {
                break;
            }
            if (chunk->corner_count == 2)
            {
                pipe->indices[index_count++] = output[0];
                pipe->indices[index_count++] = output[1];
                continue;
            }
            for (k = 2; k < count; ++k)
            {
                pipe->indices[index_count++] = output[0];
                pipe->indices[index_count++] = output[k - 1];
                pipe->indices[index_count++] = output[k];
            }
        }
        if (primitive < chunk->count && !index_count)
            return E_OUTOFMEMORY;
        if (index_count)
            xddm_stream_draw(stream, list, index_count / chunk->corner_count, pipe->indices);
        xddm_stream_trim(stream, index_count ? extra - used : chunk->vertex_count + extra);
    }
    return S_OK;
}

HRESULT xddm_vertex_draw(struct xddm_vertex_pipe *pipe, const struct xddm_vertex_setup *setup,
        struct xddm_stream *stream, enum xddm_primitive primitive, unsigned int start, unsigned int count,
        const void *indices, unsigned int index_size, int base_vertex)
{
    unsigned int total = xddm_primitive_count(primitive, count), first = 0, corner_count, corners[3];
    unsigned int vertex_limit, index_limit, chunk_limit, low, high, index, i, k;
    BOOL list = primitive == XDDM_POINT_LIST || primitive == XDDM_LINE_LIST || primitive == XDDM_TRIANGLE_LIST;
    enum xddm_primitive list_type;
    struct xddm_vertex_state state;
    struct xddm_chunk chunk;
    DWORD any, all;
    BOOL gathered, keep;
    BYTE *vertices;
    HRESULT hr;

    if (!total)
        return S_OK;
    setup_state(&state, setup, &pipe->run, primitive == XDDM_POINT_LIST);
    if (!setup->program && !setup->layout && !state.attributes[WINED3D_FFP_POSITION].data)
        return S_OK;
    corner_count = primitive_corners(primitive, 0, corners);
    list_type = corner_count == 1 ? XDDM_POINT_LIST : corner_count == 2 ? XDDM_LINE_LIST : XDDM_TRIANGLE_LIST;
    vertex_limit = xddm_stream_vertex_limit(stream, state.stride) - XDDM_POLYGON_VERTICES;
    index_limit = xddm_stream_index_limit(stream);
    chunk_limit = min(index_limit / corner_count, 0xfffe);
    indices = index_size ? (const BYTE *)indices + start * index_size : NULL;
    if (!index_size)
        base_vertex += start;

    for (; first < total; first += chunk.count)
    {
        chunk.primitive = primitive;
        chunk.corner_count = corner_count;
        chunk.count = min(total - first, chunk_limit);
        for (;;)
        {
            low = ~0u;
            high = 0;
            for (i = 0; i < chunk.count; ++i)
            {
                primitive_corners(primitive, first + i, corners);
                for (k = 0; k < corner_count; ++k)
                {
                    index = source_index(indices, index_size, corners[k], base_vertex);
                    low = min(low, index);
                    high = max(high, index);
                }
            }
            gathered = high - low >= chunk.count * corner_count || corner_count == 1;
            chunk.vertex_count = gathered ? chunk.count * corner_count : high - low + 1;
            if (chunk.vertex_count <= vertex_limit)
                break;
            chunk.count = vertex_limit / corner_count;
        }

        keep = !gathered && (list || (primitive == XDDM_TRIANGLE_FAN ? !first : !(first & 1) || primitive == XDDM_LINE_STRIP));
        if (keep && first + chunk.count < total && primitive == XDDM_TRIANGLE_STRIP && chunk.count > 1)
            chunk.count &= ~1u;

        if (!wined3d_array_reserve((void **)&pipe->clip, &pipe->clip_capacity, chunk.vertex_count, sizeof(*pipe->clip))
                || !wined3d_array_reserve((void **)&pipe->corners, &pipe->corner_capacity,
                chunk.count * corner_count, sizeof(*pipe->corners))
                || !wined3d_array_reserve((void **)&pipe->indices, &pipe->index_capacity,
                chunk.count * corner_count, sizeof(*pipe->indices)))
            return E_OUTOFMEMORY;
        if (!(vertices = xddm_stream_begin(stream, state.fvf, state.stride, chunk.vertex_count,
                chunk.count * corner_count)))
            return E_OUTOFMEMORY;

        for (i = 0; i < chunk.count; ++i)
        {
            primitive_corners(primitive, first + i, corners);
            for (k = 0; k < corner_count; ++k)
                pipe->corners[i * corner_count + k] = source_index(indices, index_size, corners[k], base_vertex)
                        - (gathered ? 0 : low);
        }
        any = 0;
        all = ~0u;
        for (i = 0; i < chunk.vertex_count; ++i)
        {
            float *out = (float *)(vertices + i * state.stride);

            index = gathered ? pipe->corners[i] : low + i;
            if (setup->layout)
            {
                pack_vertex(&state, index, (BYTE *)out);
                continue;
            }
            if (setup->hardware)
            {
                gather_vertex(&state, index, out);
                continue;
            }
            if (setup->program)
                shade_vertex(&state, index, out, &pipe->clip[i]);
            else
                process_vertex(&state, index, out, &pipe->clip[i]);
            any |= pipe->clip[i].code;
            all &= pipe->clip[i].code;
        }
        chunk.corners = gathered ? NULL : pipe->corners;

        if (!setup->hardware && (all & ~XDDM_CLIP_MASK))
        {
            xddm_stream_trim(stream, chunk.vertex_count);
            continue;
        }
        if (!setup->hardware && corner_count == 1 && any)
        {
            draw_points(pipe, &state, stream, &chunk, vertices);
            continue;
        }
        if (!setup->hardware && (any & XDDM_CLIP_MASK))
        {
            if (FAILED(hr = draw_clipped(pipe, &state, stream, &chunk, vertices, index_limit)))
                return hr;
            continue;
        }
        if (gathered)
        {
            xddm_stream_draw(stream, list_type, chunk.count, NULL);
        }
        else if (keep && !index_size)
        {
            xddm_stream_draw(stream, primitive, chunk.count, NULL);
        }
        else if (keep)
        {
            k = xddm_primitive_vertices(primitive, chunk.count);
            for (i = 0; i < k; ++i)
                pipe->indices[i] = source_index(indices, index_size,
                        (list ? first * corner_count : first) + i, base_vertex) - low;
            xddm_stream_draw(stream, primitive, chunk.count, pipe->indices);
        }
        else
        {
            for (i = 0; i < chunk.count * corner_count; ++i)
                pipe->indices[i] = pipe->corners[i];
            xddm_stream_draw(stream, list_type, chunk.count, pipe->indices);
        }
    }
    return stream->result;
}

#ifndef XDDM_HOT_ONLY
void xddm_vertex_pipe_cleanup(struct xddm_vertex_pipe *pipe)
{
    free(pipe->clip);
    free(pipe->indices);
    free(pipe->corners);
    memset(pipe, 0, sizeof(*pipe));
}
#endif
