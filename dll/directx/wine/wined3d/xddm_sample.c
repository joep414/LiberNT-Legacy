/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex textures read on the processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "xddm_sample.h"
#include "xddm_simd.h"

#define SAMPLE_MAX_POSITION 1073741824.0f

enum sample_kind
{
    SAMPLE_UNSUPPORTED,
    SAMPLE_COLOUR,
    SAMPLE_ALPHA,
    SAMPLE_LUMINANCE,
    SAMPLE_SIGNED,
    SAMPLE_SIGNED_ALPHA,
    SAMPLE_SIGNED_LUMINANCE,
    SAMPLE_SIGNED_NORMAL,
    SAMPLE_HALF,
    SAMPLE_FLOAT,
    SAMPLE_BLOCK,
    SAMPLE_YUV,
};

struct sample_axis
{
    int texels[2];
    float fraction;
};

static enum sample_kind sample_kind(const struct wined3d_format *format)
{
    switch (format->id)
    {
        case WINED3DFMT_B8G8R8_UNORM:
        case WINED3DFMT_B8G8R8A8_UNORM:
        case WINED3DFMT_B8G8R8X8_UNORM:
        case WINED3DFMT_R8G8B8A8_UNORM:
        case WINED3DFMT_R8G8B8X8_UNORM:
        case WINED3DFMT_B5G6R5_UNORM:
        case WINED3DFMT_B5G5R5X1_UNORM:
        case WINED3DFMT_B5G5R5A1_UNORM:
        case WINED3DFMT_B4G4R4A4_UNORM:
        case WINED3DFMT_B4G4R4X4_UNORM:
        case WINED3DFMT_B2G3R3_UNORM:
        case WINED3DFMT_B2G3R3A8_UNORM:
        case WINED3DFMT_B10G10R10A2_UNORM:
        case WINED3DFMT_R10G10B10A2_UNORM:
        case WINED3DFMT_R16G16_UNORM:
        case WINED3DFMT_R16G16B16A16_UNORM:
            return SAMPLE_COLOUR;

        case WINED3DFMT_A8_UNORM:
            return SAMPLE_ALPHA;

        case WINED3DFMT_L8_UNORM:
        case WINED3DFMT_L8A8_UNORM:
        case WINED3DFMT_L4A4_UNORM:
        case WINED3DFMT_L16_UNORM:
            return SAMPLE_LUMINANCE;

        case WINED3DFMT_R8G8_SNORM:
        case WINED3DFMT_R8G8B8A8_SNORM:
        case WINED3DFMT_R16G16_SNORM:
        case WINED3DFMT_R16G16B16A16_SNORM:
            return SAMPLE_SIGNED;

        case WINED3DFMT_R10G10B10_SNORM_A2_UNORM:
            return SAMPLE_SIGNED_ALPHA;

        case WINED3DFMT_R5G5_SNORM_L6_UNORM:
        case WINED3DFMT_R8G8_SNORM_L8X8_UNORM:
            return SAMPLE_SIGNED_LUMINANCE;

        case WINED3DFMT_R8G8_SNORM_Cx:
            return SAMPLE_SIGNED_NORMAL;

        case WINED3DFMT_R16_FLOAT:
        case WINED3DFMT_R16G16_FLOAT:
        case WINED3DFMT_R16G16B16A16_FLOAT:
            return SAMPLE_HALF;

        case WINED3DFMT_R32_FLOAT:
        case WINED3DFMT_R32G32_FLOAT:
        case WINED3DFMT_R32G32B32A32_FLOAT:
            return SAMPLE_FLOAT;

        case WINED3DFMT_DXT1:
        case WINED3DFMT_DXT2:
        case WINED3DFMT_DXT3:
        case WINED3DFMT_DXT4:
        case WINED3DFMT_DXT5:
            return SAMPLE_BLOCK;

        case WINED3DFMT_YUY2:
        case WINED3DFMT_UYVY:
            return SAMPLE_YUV;

        default:
            return SAMPLE_UNSUPPORTED;
    }
}

static float unsigned_field(UINT64 pixel, unsigned int offset, unsigned int size)
{
    const DWORD mask = (1u << size) - 1;

    return (float)((DWORD)(pixel >> offset) & mask) / mask;
}

static float signed_field(UINT64 pixel, unsigned int offset, unsigned int size)
{
    const int value = (int)((DWORD)(pixel >> offset) << (32 - size)) >> (32 - size);

    return max((float)value / ((1 << (size - 1)) - 1), -1.0f);
}

static void read_fields(const struct wined3d_format *format, enum sample_kind kind, UINT64 pixel, float *out)
{
    const DWORD sizes[] = {format->red_size, format->green_size, format->blue_size, format->alpha_size};
    const DWORD offsets[] = {format->red_offset, format->green_offset, format->blue_offset, format->alpha_offset};
    unsigned int i;

    for (i = 0; i < 4; ++i)
    {
        if (!sizes[i])
            continue;
        if (kind == SAMPLE_COLOUR || kind == SAMPLE_ALPHA || kind == SAMPLE_LUMINANCE || (i == 3 && kind == SAMPLE_SIGNED_ALPHA))
            out[i] = unsigned_field(pixel, offsets[i], sizes[i]);
        else
            out[i] = signed_field(pixel, offsets[i], sizes[i]);
    }
}

static void read_block(const struct wined3d_format *format, const struct xddm_mipmap_level *level,
        unsigned int x, unsigned int y, const BYTE *slice, float *out)
{
    const BYTE *block = slice + y / 4 * level->row_pitch + x / 4 * format->block_byte_count;
    DWORD texels[4][4];
    DWORD texel;

    format->decompress(block, (BYTE *)texels, format->block_byte_count, format->block_byte_count,
            sizeof(texels[0]), sizeof(texels), 4, 4, 1);
    texel = texels[y % 4][x % 4];
    out[0] = unsigned_field(texel, 16, 8);
    out[1] = unsigned_field(texel, 8, 8);
    out[2] = unsigned_field(texel, 0, 8);
    out[3] = unsigned_field(texel, 24, 8);
}

static void read_yuv(const struct wined3d_format *format, const BYTE *row, unsigned int x, float *out)
{
    const unsigned int chroma = format->id == WINED3DFMT_YUY2;
    const BYTE *pair = row + x / 2 * 4;
    const int luminance = 298 * (pair[!chroma + x % 2 * 2] - 16) + 128;
    const int u = pair[chroma] - 128, v = pair[chroma + 2] - 128;
    const int colours[] = {luminance + 409 * v, luminance - 100 * u - 208 * v, luminance + 516 * u};
    unsigned int i;

    for (i = 0; i < 3; ++i)
        out[i] = min(max(colours[i], 0) / 256, 255) / 255.0f;
}

static void decode_srgb(float *colour)
{
    unsigned int i;

    for (i = 0; i < 3; ++i)
        colour[i] = colour[i] <= 0.04045f ? colour[i] / 12.92f : powf((colour[i] + 0.055f) / 1.055f, 2.4f);
}

static void read_texel(const struct xddm_sample_texture *texture, const struct xddm_mipmap_level *level,
        int x, int y, int z, float *out)
{
    const struct wined3d_format *format = texture->format;
    const enum sample_kind kind = sample_kind(format);
    const BYTE *slice, *row, *data;
    unsigned int i;
    UINT64 pixel = 0;

    if (x < 0 || y < 0 || z < 0)
    {
        memcpy(out, texture->desc.border_color, 4 * sizeof(*out));
        return;
    }
    slice = level->data + z * level->slice_pitch;
    row = slice + y * level->row_pitch;
    data = row + x * format->byte_count;
    out[0] = out[1] = out[2] = out[3] = 1.0f;
    switch (kind)
    {
        case SAMPLE_HALF:
            for (i = 0; i < format->byte_count / sizeof(WORD); ++i)
                out[i] = float_16_to_32((const WORD *)data + i);
            return;
        case SAMPLE_FLOAT:
            memcpy(out, data, format->byte_count);
            return;
        case SAMPLE_BLOCK:
            read_block(format, level, x, y, slice, out);
            break;
        case SAMPLE_YUV:
            read_yuv(format, row, x, out);
            break;
        default:
            memcpy(&pixel, data, format->byte_count);
            read_fields(format, kind, pixel, out);
            break;
    }
    if (kind == SAMPLE_ALPHA)
        out[0] = out[1] = out[2] = 0.0f;
    else if (kind == SAMPLE_LUMINANCE)
        out[0] = out[1] = out[2] = unsigned_field(pixel, 0,
                format->alpha_size ? format->alpha_size : 8 * format->byte_count);
    else if (kind == SAMPLE_SIGNED_LUMINANCE)
        out[2] = format->id == WINED3DFMT_R5G5_SNORM_L6_UNORM ? unsigned_field(pixel, 10, 6) : unsigned_field(pixel, 16, 8);
    else if (kind == SAMPLE_SIGNED_NORMAL)
    {
        out[0] = signed_field(pixel, 0, 8);
        out[1] = signed_field(pixel, 8, 8);
        out[2] = sqrtf(max(1.0f - out[0] * out[0] - out[1] * out[1], 0.0f));
    }
    if (texture->desc.srgb_decode)
        decode_srgb(out);
}

static int place_texel(int texel, int size, enum wined3d_texture_address mode)
{
    switch (mode)
    {
        case WINED3D_TADDRESS_WRAP:
            texel %= size;
            return texel < 0 ? texel + size : texel;
        case WINED3D_TADDRESS_MIRROR:
            texel %= 2 * size;
            if (texel < 0)
                texel += 2 * size;
            return texel < size ? texel : 2 * size - 1 - texel;
        case WINED3D_TADDRESS_BORDER:
            return texel < size ? texel : -1;
        case WINED3D_TADDRESS_MIRROR_ONCE:
            return min(texel < 0 ? -1 - texel : texel, size - 1);
        default:
            return min(max(texel, 0), size - 1);
    }
}

static struct sample_axis place_axis(float coordinate, int size, enum wined3d_texture_address mode, BOOL linear)
{
    struct sample_axis axis;
    float position;
    int texel;

    position = coordinate * size - (linear ? 0.5f : 0.0f);
    if (!(position >= -SAMPLE_MAX_POSITION))
        position = -SAMPLE_MAX_POSITION;
    position = min(position, SAMPLE_MAX_POSITION);
    texel = floorf(position);
    axis.texels[0] = place_texel(texel, size, mode);
    axis.texels[1] = linear ? place_texel(texel + 1, size, mode) : axis.texels[0];
    axis.fraction = linear ? position - texel : 0.0f;
    return axis;
}

static void read_level(const struct xddm_sample_texture *texture, unsigned int face, unsigned int index,
        const float *coordinates, enum wined3d_texture_filter_type filter, float *out)
{
    const struct wined3d_sampler_desc *desc = &texture->desc;
    const struct xddm_mipmap_level *level = &texture->levels[face][index];
    const BOOL linear = filter >= WINED3D_TEXF_LINEAR, cube = texture->face_count > 1;
    struct sample_axis x, y, z;
    float texel[4], weight;
    unsigned int i;

    x = place_axis(coordinates[0], level->width, cube ? WINED3D_TADDRESS_CLAMP : desc->address_u, linear);
    y = place_axis(coordinates[1], level->height, cube ? WINED3D_TADDRESS_CLAMP : desc->address_v, linear);
    z = place_axis(coordinates[2], level->depth, level->depth > 1 ? desc->address_w : WINED3D_TADDRESS_CLAMP, linear);
    memset(out, 0, 4 * sizeof(*out));
    for (i = 0; i < 8; ++i)
    {
        weight = (i & 1 ? x.fraction : 1.0f - x.fraction) * (i & 2 ? y.fraction : 1.0f - y.fraction)
                * (i & 4 ? z.fraction : 1.0f - z.fraction);
        if (weight == 0.0f)
            continue;
        read_texel(texture, level, x.texels[i & 1], y.texels[i >> 1 & 1], z.texels[i >> 2], texel);
        add_scaled4(out, texel, weight);
    }
}

static unsigned int select_face(const float *direction, float *coordinates)
{
    static const struct
    {
        BYTE s, t;
        signed char s_sign, t_sign;
    }
    faces[] =
    {
        {2, 1, -1, -1}, {2, 1, 1, -1}, {0, 2, 1, 1}, {0, 2, 1, -1}, {0, 1, 1, -1}, {0, 1, -1, -1},
    };
    const float x = fabsf(direction[0]), y = fabsf(direction[1]), z = fabsf(direction[2]);
    const unsigned int axis = x >= y && x >= z ? 0 : y >= z ? 1 : 2;
    const unsigned int face = 2 * axis + (direction[axis] < 0.0f);
    const float length = fabsf(direction[axis]);

    coordinates[0] = (faces[face].s_sign * direction[faces[face].s] / length + 1.0f) / 2.0f;
    coordinates[1] = (faces[face].t_sign * direction[faces[face].t] / length + 1.0f) / 2.0f;
    coordinates[2] = 0.0f;
    return face;
}

#ifndef XDDM_HOT_ONLY
BOOL xddm_sample_supported(const struct wined3d_format *format)
{
    return sample_kind(format) != SAMPLE_UNSUPPORTED;
}
#endif

void xddm_sample(const struct xddm_sample_texture *texture, const float *coordinates, float *out)
{
    static const float missing[] = {0.0f, 0.0f, 0.0f, 1.0f};
    const struct wined3d_sampler_desc *desc = &texture->desc;
    enum wined3d_texture_filter_type filter;
    unsigned int face = 0, level, last, i;
    float position[3], next[4], lod;

    if (!texture->format)
    {
        memcpy(out, missing, sizeof(missing));
        return;
    }
    if (texture->face_count > 1)
        face = select_face(coordinates, position);
    else
        memcpy(position, coordinates, sizeof(position));

    last = texture->level_count - 1;
    lod = coordinates[3] + desc->lod_bias;
    if (!(lod > 0.0f) || desc->mip_filter == WINED3D_TEXF_NONE)
    {
        lod = 0.0f;
        filter = desc->mag_filter;
    }
    else
    {
        filter = desc->min_filter;
    }
    lod = min(max(lod, (float)desc->mip_base_level), (float)last);
    level = desc->mip_filter == WINED3D_TEXF_LINEAR ? lod : lod + 0.5f;
    read_level(texture, face, level, position, filter, out);
    lod -= level;
    if (desc->mip_filter != WINED3D_TEXF_LINEAR || lod <= 0.0f)
        return;
    read_level(texture, face, level + 1, position, filter, next);
    for (i = 0; i < 4; ++i)
        out[i] += (next[i] - out[i]) * lod;
}
