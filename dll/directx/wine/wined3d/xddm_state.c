/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D state for an XDDM display driver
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

#include "xddm_state.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3d);

#define XDDM_RS_TEXTUREPERSPECTIVE 4
#define XDDM_RS_COLORKEYENABLE 41
#define XDDM_RS_ZBIAS 47
#define XDDM_MAX_ZBIAS 16

#define XDDM_TSS_TEXTUREMAP 0
#define XDDM_TSS_ADDRESSU 13
#define XDDM_TSS_ADDRESSV 14
#define XDDM_TSS_BORDERCOLOR 15
#define XDDM_TSS_MAGFILTER 16
#define XDDM_TSS_MINFILTER 17
#define XDDM_TSS_MIPFILTER 18
#define XDDM_TSS_MIPMAPLODBIAS 19
#define XDDM_TSS_MAXMIPLEVEL 20
#define XDDM_TSS_MAXANISOTROPY 21
#define XDDM_TSS_ADDRESSW 25
#define XDDM_TSS_SRGBTEXTURE 29
#define XDDM_TSS_CONSTANT 32

#define XDDM_VERTEX_WRAPS 8

struct xddm_state_entry
{
    BYTE from, to, level;
};

static const struct xddm_state_entry plain_render_states[] =
{
    { WINED3D_RS_ANTIALIAS, WINED3D_RS_ANTIALIAS, 7 },
    { WINED3D_RS_FILLMODE, D3DRS_FILLMODE, 7 },
    { WINED3D_RS_SHADEMODE, D3DRS_SHADEMODE, 7 },
    { WINED3D_RS_LINEPATTERN, WINED3D_RS_LINEPATTERN, 7 },
    { WINED3D_RS_ZWRITEENABLE, D3DRS_ZWRITEENABLE, 7 },
    { WINED3D_RS_ALPHATESTENABLE, D3DRS_ALPHATESTENABLE, 7 },
    { WINED3D_RS_LASTPIXEL, D3DRS_LASTPIXEL, 7 },
    { WINED3D_RS_CULLMODE, D3DRS_CULLMODE, 7 },
    { WINED3D_RS_ZFUNC, D3DRS_ZFUNC, 7 },
    { WINED3D_RS_ALPHAREF, D3DRS_ALPHAREF, 7 },
    { WINED3D_RS_ALPHAFUNC, D3DRS_ALPHAFUNC, 7 },
    { WINED3D_RS_DITHERENABLE, D3DRS_DITHERENABLE, 7 },
    { WINED3D_RS_FOGENABLE, D3DRS_FOGENABLE, 7 },
    { WINED3D_RS_SPECULARENABLE, D3DRS_SPECULARENABLE, 7 },
    { WINED3D_RS_STIPPLEDALPHA, WINED3D_RS_STIPPLEDALPHA, 7 },
    { WINED3D_RS_FOGCOLOR, D3DRS_FOGCOLOR, 7 },
    { WINED3D_RS_FOGSTART, D3DRS_FOGSTART, 7 },
    { WINED3D_RS_FOGEND, D3DRS_FOGEND, 7 },
    { WINED3D_RS_FOGDENSITY, D3DRS_FOGDENSITY, 7 },
    { WINED3D_RS_STENCILFAIL, D3DRS_STENCILFAIL, 7 },
    { WINED3D_RS_STENCILZFAIL, D3DRS_STENCILZFAIL, 7 },
    { WINED3D_RS_STENCILPASS, D3DRS_STENCILPASS, 7 },
    { WINED3D_RS_STENCILFUNC, D3DRS_STENCILFUNC, 7 },
    { WINED3D_RS_STENCILREF, D3DRS_STENCILREF, 7 },
    { WINED3D_RS_STENCILMASK, D3DRS_STENCILMASK, 7 },
    { WINED3D_RS_STENCILWRITEMASK, D3DRS_STENCILWRITEMASK, 7 },
    { WINED3D_RS_TEXTUREFACTOR, D3DRS_TEXTUREFACTOR, 7 },
    { WINED3D_RS_POINTSPRITEENABLE, D3DRS_POINTSPRITEENABLE, 8 },
    { WINED3D_RS_MULTISAMPLEANTIALIAS, D3DRS_MULTISAMPLEANTIALIAS, 8 },
    { WINED3D_RS_MULTISAMPLEMASK, D3DRS_MULTISAMPLEMASK, 8 },
    { WINED3D_RS_BLENDOP, D3DRS_BLENDOP, 8 },
    { WINED3D_RS_POINTSIZE, D3DRS_POINTSIZE, 8 },
    { WINED3D_RS_POINTSIZE_MIN, D3DRS_POINTSIZE_MIN, 8 },
    { WINED3D_RS_POINTSIZE_MAX, D3DRS_POINTSIZE_MAX, 8 },
    { WINED3D_RS_SCISSORTESTENABLE, D3DRS_SCISSORTESTENABLE, 9 },
    { WINED3D_RS_SLOPESCALEDEPTHBIAS, D3DRS_SLOPESCALEDEPTHBIAS, 9 },
    { WINED3D_RS_ANTIALIASEDLINEENABLE, D3DRS_ANTIALIASEDLINEENABLE, 9 },
    { WINED3D_RS_TWOSIDEDSTENCILMODE, D3DRS_TWOSIDEDSTENCILMODE, 9 },
    { WINED3D_RS_BACK_STENCILFAIL, D3DRS_CCW_STENCILFAIL, 9 },
    { WINED3D_RS_BACK_STENCILZFAIL, D3DRS_CCW_STENCILZFAIL, 9 },
    { WINED3D_RS_BACK_STENCILPASS, D3DRS_CCW_STENCILPASS, 9 },
    { WINED3D_RS_BACK_STENCILFUNC, D3DRS_CCW_STENCILFUNC, 9 },
    { WINED3D_RS_COLORWRITEENABLE1, D3DRS_COLORWRITEENABLE1, 9 },
    { WINED3D_RS_COLORWRITEENABLE2, D3DRS_COLORWRITEENABLE2, 9 },
    { WINED3D_RS_COLORWRITEENABLE3, D3DRS_COLORWRITEENABLE3, 9 },
    { WINED3D_RS_BLENDFACTOR, D3DRS_BLENDFACTOR, 9 },
    { WINED3D_RS_SRGBWRITEENABLE, D3DRS_SRGBWRITEENABLE, 9 },
    { WINED3D_RS_SEPARATEALPHABLENDENABLE, D3DRS_SEPARATEALPHABLENDENABLE, 9 },
    { WINED3D_RS_SRCBLENDALPHA, D3DRS_SRCBLENDALPHA, 9 },
    { WINED3D_RS_DESTBLENDALPHA, D3DRS_DESTBLENDALPHA, 9 },
    { WINED3D_RS_BLENDOPALPHA, D3DRS_BLENDOPALPHA, 9 },
};

static const struct xddm_state_entry patch_render_states[] =
{
    { WINED3D_RS_PATCHEDGESTYLE, D3DRS_PATCHEDGESTYLE, 8 },
    { WINED3D_RS_PATCHSEGMENTS, WINED3D_RS_PATCHSEGMENTS, 8 },
    { WINED3D_RS_POSITIONDEGREE, D3DRS_POSITIONDEGREE, 8 },
    { WINED3D_RS_NORMALDEGREE, D3DRS_NORMALDEGREE, 8 },
    { WINED3D_RS_MINTESSELLATIONLEVEL, D3DRS_MINTESSELLATIONLEVEL, 9 },
    { WINED3D_RS_MAXTESSELLATIONLEVEL, D3DRS_MAXTESSELLATIONLEVEL, 9 },
    { WINED3D_RS_ADAPTIVETESS_X, D3DRS_ADAPTIVETESS_X, 9 },
    { WINED3D_RS_ADAPTIVETESS_Y, D3DRS_ADAPTIVETESS_Y, 9 },
    { WINED3D_RS_ADAPTIVETESS_Z, D3DRS_ADAPTIVETESS_Z, 9 },
    { WINED3D_RS_ADAPTIVETESS_W, D3DRS_ADAPTIVETESS_W, 9 },
    { WINED3D_RS_ENABLEADAPTIVETESSELLATION, D3DRS_ENABLEADAPTIVETESSELLATION, 9 },
};

static const struct xddm_state_entry hardware_render_states[] =
{
    { WINED3D_RS_CLIPPING, D3DRS_CLIPPING, 7 },
    { WINED3D_RS_LIGHTING, D3DRS_LIGHTING, 7 },
    { WINED3D_RS_AMBIENT, D3DRS_AMBIENT, 7 },
    { WINED3D_RS_FOGVERTEXMODE, D3DRS_FOGVERTEXMODE, 7 },
    { WINED3D_RS_RANGEFOGENABLE, D3DRS_RANGEFOGENABLE, 7 },
    { WINED3D_RS_COLORVERTEX, D3DRS_COLORVERTEX, 7 },
    { WINED3D_RS_LOCALVIEWER, D3DRS_LOCALVIEWER, 7 },
    { WINED3D_RS_NORMALIZENORMALS, D3DRS_NORMALIZENORMALS, 7 },
    { WINED3D_RS_DIFFUSEMATERIALSOURCE, D3DRS_DIFFUSEMATERIALSOURCE, 7 },
    { WINED3D_RS_SPECULARMATERIALSOURCE, D3DRS_SPECULARMATERIALSOURCE, 7 },
    { WINED3D_RS_AMBIENTMATERIALSOURCE, D3DRS_AMBIENTMATERIALSOURCE, 7 },
    { WINED3D_RS_EMISSIVEMATERIALSOURCE, D3DRS_EMISSIVEMATERIALSOURCE, 7 },
    { WINED3D_RS_VERTEXBLEND, D3DRS_VERTEXBLEND, 7 },
    { WINED3D_RS_POINTSCALEENABLE, D3DRS_POINTSCALEENABLE, 8 },
    { WINED3D_RS_POINTSCALE_A, D3DRS_POINTSCALE_A, 8 },
    { WINED3D_RS_POINTSCALE_B, D3DRS_POINTSCALE_B, 8 },
    { WINED3D_RS_POINTSCALE_C, D3DRS_POINTSCALE_C, 8 },
};

static const struct xddm_state_entry bump_stage_states[] =
{
    { WINED3D_TSS_BUMPENV_MAT00, D3DTSS_BUMPENVMAT00, 7 },
    { WINED3D_TSS_BUMPENV_MAT01, D3DTSS_BUMPENVMAT01, 7 },
    { WINED3D_TSS_BUMPENV_MAT10, D3DTSS_BUMPENVMAT10, 7 },
    { WINED3D_TSS_BUMPENV_MAT11, D3DTSS_BUMPENVMAT11, 7 },
    { WINED3D_TSS_BUMPENV_LSCALE, D3DTSS_BUMPENVLSCALE, 7 },
    { WINED3D_TSS_BUMPENV_LOFFSET, D3DTSS_BUMPENVLOFFSET, 7 },
};

static const struct xddm_state_entry plain_stage_states[] =
{
    { WINED3D_TSS_COLOR_OP, D3DTSS_COLOROP, 7 },
    { WINED3D_TSS_COLOR_ARG1, D3DTSS_COLORARG1, 7 },
    { WINED3D_TSS_COLOR_ARG2, D3DTSS_COLORARG2, 7 },
    { WINED3D_TSS_ALPHA_OP, D3DTSS_ALPHAOP, 7 },
    { WINED3D_TSS_ALPHA_ARG1, D3DTSS_ALPHAARG1, 7 },
    { WINED3D_TSS_ALPHA_ARG2, D3DTSS_ALPHAARG2, 7 },
    { WINED3D_TSS_COLOR_ARG0, D3DTSS_COLORARG0, 8 },
    { WINED3D_TSS_ALPHA_ARG0, D3DTSS_ALPHAARG0, 8 },
    { WINED3D_TSS_RESULT_ARG, D3DTSS_RESULTARG, 8 },
    { WINED3D_TSS_CONSTANT, XDDM_TSS_CONSTANT, 9 },
};

static DWORD float_bits(float value)
{
    DWORD bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static float bits_float(DWORD bits)
{
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

static DWORD pack_colour(const float *colour)
{
    static const BYTE shifts[] = { 16, 8, 0, 24 };
    DWORD result = 0;
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(shifts); ++i)
        result |= (DWORD)(min(max(colour[i], 0.0f), 1.0f) * 255.0f + 0.5f) << shifts[i];
    return result;
}

static void apply_states(struct xddm_stream *stream, const struct xddm_draw_state *draw,
        const struct xddm_state_entry *entries, unsigned int count)
{
    unsigned int i;

    for (i = 0; i < count; ++i)
        if (entries[i].level <= draw->level)
            xddm_stream_render_state(stream, entries[i].to, draw->state->render_states[entries[i].from]);
}

static BOOL lighting_fits(const struct wined3d_ffp_vs_settings *settings, const D3DCAPS9 *caps)
{
    unsigned int positional = settings->point_light_count + settings->spot_light_count;

    if (!settings->lighting)
        return TRUE;
    if (settings->parallel_point_light_count)
        return FALSE;
    if (positional + settings->directional_light_count > min(caps->MaxActiveLights, XDDM_LIGHTS))
        return FALSE;
    if (positional && !(caps->VertexProcessingCaps & D3DVTXPCAPS_POSITIONALLIGHTS))
        return FALSE;
    if (settings->directional_light_count && !(caps->VertexProcessingCaps & D3DVTXPCAPS_DIRECTIONALLIGHTS))
        return FALSE;
    if (settings->localviewer && !(caps->VertexProcessingCaps & D3DVTXPCAPS_LOCALVIEWER))
        return FALSE;
    return !settings->diffuse || (caps->VertexProcessingCaps & D3DVTXPCAPS_MATERIALSOURCE7);
}

static BOOL use_hardware_transform(const struct xddm_draw_state *draw, unsigned int stage_count)
{
    const struct wined3d_ffp_vs_settings *settings = &draw->settings;
    const struct wined3d_state *state = draw->state;
    const D3DCAPS9 *caps = draw->caps;
    unsigned int i, mode;

    if (draw->layout)
        return TRUE;
    if (!(caps->DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) || settings->transformed || draw->program
            || state->render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING]
            || (settings->per_vertex_point_size && !draw->setup.point_size))
        return FALSE;
    if (settings->vertexblends && settings->vertexblends + 1 > caps->MaxVertexBlendMatrices)
        return FALSE;
    if (state->extra_vs_args.clip_planes >> min(caps->MaxUserClipPlanes, XDDM_CLIP_PLANES))
        return FALSE;
    if (!lighting_fits(settings, caps))
        return FALSE;
    for (i = 0; i < stage_count; ++i)
    {
        if (!draw->textures[i].id)
            continue;
        mode = state->texture_states[i][WINED3D_TSS_TEXCOORD_INDEX] & 0xffff0000;
        if (mode == WINED3DTSS_TCI_PASSTHRU)
            continue;
        if (mode == WINED3DTSS_TCI_SPHEREMAP || !(caps->VertexProcessingCaps & D3DVTXPCAPS_TEXGEN))
            return FALSE;
    }
    return TRUE;
}

static unsigned int count_stages(const struct xddm_draw_state *draw)
{
    unsigned int i, limit = min(draw->caps->MaxTextureBlendStages, WINED3D_MAX_FFP_TEXTURES);

    for (i = 0; i < limit; ++i)
        if (draw->state->texture_states[i][WINED3D_TSS_COLOR_OP] == WINED3D_TOP_DISABLE)
            break;
    return i;
}

static BOOL is_texture_argument(DWORD argument)
{
    return (argument & WINED3DTA_SELECTMASK) == WINED3DTA_TEXTURE;
}

static BOOL operation_reads_texture(DWORD operation, DWORD arg0, DWORD arg1, DWORD arg2)
{
    switch (operation)
    {
        case WINED3D_TOP_DISABLE:
            return FALSE;
        case WINED3D_TOP_SELECT_ARG1:
            return is_texture_argument(arg1);
        case WINED3D_TOP_SELECT_ARG2:
            return is_texture_argument(arg2);
        case WINED3D_TOP_BLEND_TEXTURE_ALPHA:
        case WINED3D_TOP_BLEND_TEXTURE_ALPHA_PM:
        case WINED3D_TOP_BUMPENVMAP:
        case WINED3D_TOP_BUMPENVMAP_LUMINANCE:
            return TRUE;
        case WINED3D_TOP_MULTIPLY_ADD:
        case WINED3D_TOP_LERP:
            if (is_texture_argument(arg0))
                return TRUE;
            break;
        default:
            break;
    }
    return is_texture_argument(arg1) || is_texture_argument(arg2);
}

static DWORD magnify_filter(const struct xddm_draw_state *draw, const struct wined3d_sampler_desc *desc)
{
    if (desc->mag_filter != WINED3D_TEXF_LINEAR)
        return 1;
    if (desc->max_anisotropy > 1 && (draw->caps->TextureFilterCaps & D3DPTFILTERCAPS_MAGFANISOTROPIC))
        return draw->level < 8 ? 5 : 3;
    return 2;
}

static DWORD minify_filter(const struct xddm_draw_state *draw, const struct wined3d_sampler_desc *desc)
{
    if (desc->min_filter != WINED3D_TEXF_LINEAR)
        return 1;
    if (desc->max_anisotropy > 1 && (draw->caps->TextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC))
        return 3;
    return 2;
}

static void apply_sampler(const struct xddm_draw_state *draw, struct xddm_stream *stream, unsigned int stage,
        const struct wined3d_sampler_desc *desc, const struct xddm_texture_state *texture)
{
    DWORD mip_filter = texture->mipmapped ? desc->mip_filter : WINED3D_TEXF_NONE;

    xddm_stream_stage_state(stream, stage, XDDM_TSS_ADDRESSU, desc->address_u);
    xddm_stream_stage_state(stream, stage, XDDM_TSS_ADDRESSV, desc->address_v);
    if (draw->level >= 8)
        xddm_stream_stage_state(stream, stage, XDDM_TSS_ADDRESSW, desc->address_w);
    xddm_stream_stage_state(stream, stage, XDDM_TSS_BORDERCOLOR, pack_colour(desc->border_color));
    xddm_stream_stage_state(stream, stage, XDDM_TSS_MAGFILTER, magnify_filter(draw, desc));
    xddm_stream_stage_state(stream, stage, XDDM_TSS_MINFILTER, minify_filter(draw, desc));
    xddm_stream_stage_state(stream, stage, XDDM_TSS_MIPFILTER, draw->level < 8 ? mip_filter + 1 : mip_filter);
    xddm_stream_stage_state(stream, stage, XDDM_TSS_MIPMAPLODBIAS, float_bits(desc->lod_bias));
    xddm_stream_stage_state(stream, stage, XDDM_TSS_MAXMIPLEVEL, max(desc->mip_base_level, texture->lod));
    xddm_stream_stage_state(stream, stage, XDDM_TSS_MAXANISOTROPY, desc->max_anisotropy);
    if (draw->level >= 9)
        xddm_stream_stage_state(stream, stage, XDDM_TSS_SRGBTEXTURE, !!desc->srgb_decode);
}

static void apply_pixel_sampler(const struct xddm_draw_state *draw, struct xddm_stream *stream, unsigned int stage)
{
    const struct wined3d_sampler *sampler = draw->state->sampler[WINED3D_SHADER_TYPE_PIXEL][stage];

    if (sampler && draw->textures[stage].id)
        apply_sampler(draw, stream, stage, &sampler->desc, &draw->textures[stage]);
}

static void apply_bump_states(const struct xddm_draw_state *draw, struct xddm_stream *stream, unsigned int stage)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(bump_stage_states); ++i)
        xddm_stream_stage_state(stream, stage, bump_stage_states[i].to,
                draw->state->texture_states[stage][bump_stage_states[i].from]);
}

static void apply_stage(struct xddm_draw_state *draw, struct xddm_stream *stream, unsigned int stage)
{
    const struct xddm_texture_state *texture = &draw->textures[stage];
    const uint32_t *states = draw->state->texture_states[stage];
    BOOL colour_missing, alpha_missing;
    unsigned int i;
    DWORD value;

    colour_missing = !texture->id && operation_reads_texture(states[WINED3D_TSS_COLOR_OP],
            states[WINED3D_TSS_COLOR_ARG0], states[WINED3D_TSS_COLOR_ARG1], states[WINED3D_TSS_COLOR_ARG2]);
    alpha_missing = !texture->id && operation_reads_texture(states[WINED3D_TSS_ALPHA_OP],
            states[WINED3D_TSS_ALPHA_ARG0], states[WINED3D_TSS_ALPHA_ARG1], states[WINED3D_TSS_ALPHA_ARG2]);

    xddm_stream_stage_state(stream, stage, XDDM_TSS_TEXTUREMAP, texture->id);
    for (i = 0; i < ARRAY_SIZE(plain_stage_states); ++i)
    {
        if (plain_stage_states[i].level > draw->level)
            continue;
        value = states[plain_stage_states[i].from];
        if (colour_missing && plain_stage_states[i].from == WINED3D_TSS_COLOR_OP)
            value = WINED3D_TOP_SELECT_ARG1;
        else if (colour_missing && plain_stage_states[i].from == WINED3D_TSS_COLOR_ARG1)
            value = WINED3DTA_CURRENT;
        else if (alpha_missing && plain_stage_states[i].from == WINED3D_TSS_ALPHA_OP)
            value = WINED3D_TOP_SELECT_ARG1;
        else if (alpha_missing && plain_stage_states[i].from == WINED3D_TSS_ALPHA_ARG1)
            value = WINED3DTA_CURRENT;
        xddm_stream_stage_state(stream, stage, plain_stage_states[i].to, value);
    }
    apply_bump_states(draw, stream, stage);
    apply_pixel_sampler(draw, stream, stage);
}

static unsigned int coordinate_components(const struct xddm_draw_state *draw, unsigned int stage, DWORD count)
{
    const struct wined3d_stream_info *info = draw->stream_info;
    unsigned int element, set;
    DWORD mask;

    if (draw->program)
    {
        mask = xddm_program_output(draw->program, XDDM_OUTPUT_TEXTURE + stage);
        return mask & 8 ? 4 : mask & 4 ? 3 : mask & 2 || !mask ? 2 : 1;
    }
    if (count && !draw->settings.transformed)
        return min(count, 4);
    if (draw->settings.texgen[stage] & 0xffff0000)
        return 3;
    set = draw->settings.texgen[stage] & 0xffff;
    element = WINED3D_FFP_TEXCOORD0 + set;
    if (set >= WINED3D_MAX_FFP_TEXTURES || !(info->use_map & (1u << element)))
        return 2;
    return min(info->elements[element].format->component_count, 4);
}

static void apply_software_coordinates(struct xddm_draw_state *draw, struct xddm_stream *stream, unsigned int stage)
{
    static const BYTE divisors[] = { 3, 3, 1, 2, 3 };
    const uint32_t *states = draw->state->texture_states[stage];
    struct xddm_vertex_setup *setup = &draw->setup;
    struct xddm_vertex_texture *texture = &setup->textures[setup->texture_count];
    DWORD flags = states[WINED3D_TSS_TEXTURE_TRANSFORM_FLAGS], transform = 0;
    DWORD count = flags & ~WINED3D_TTFF_PROJECTED;
    unsigned int set = draw->program ? stage : states[WINED3D_TSS_TEXCOORD_INDEX] & 0xffff;

    texture->stage = stage;
    texture->components = draw->textures[stage].components;
    if (draw->pixel && !draw->pixel->projects)
        flags = count;
    if (draw->pixel)
        texture->components = flags & WINED3D_TTFF_PROJECTED ? max(min(count, 4), 3) - 1
                : coordinate_components(draw, stage, count);
    texture->wrap = set < XDDM_VERTEX_WRAPS ? draw->state->render_states[WINED3D_RS_WRAP0 + set] : 0;
    texture->projection = XDDM_PROJECTION_NONE;
    texture->divisor = 3;
    if (flags & WINED3D_TTFF_PROJECTED)
    {
        if ((draw->settings.transformed || draw->program) && count < ARRAY_SIZE(divisors))
            texture->divisor = divisors[count];
        texture->projection = XDDM_PROJECTION_DIVIDE;
        if (draw->caps->TextureCaps & D3DPTEXTURECAPS_PROJECTED)
        {
            texture->projection = XDDM_PROJECTION_EMIT;
            transform = (texture->components + 1) | WINED3D_TTFF_PROJECTED;
        }
    }
    xddm_stream_stage_state(stream, stage, D3DTSS_TEXCOORDINDEX, setup->texture_count);
    xddm_stream_stage_state(stream, stage, D3DTSS_TEXTURETRANSFORMFLAGS, transform);
    xddm_stream_render_state(stream, D3DRS_WRAP0 + setup->texture_count, texture->wrap);
    ++setup->texture_count;
}

static void apply_hardware_coordinates(struct xddm_draw_state *draw, struct xddm_stream *stream, unsigned int stage)
{
    const uint32_t *states = draw->state->texture_states[stage];

    xddm_stream_stage_state(stream, stage, D3DTSS_TEXCOORDINDEX, states[WINED3D_TSS_TEXCOORD_INDEX]);
    xddm_stream_stage_state(stream, stage, D3DTSS_TEXTURETRANSFORMFLAGS, states[WINED3D_TSS_TEXTURE_TRANSFORM_FLAGS]);
    if (states[WINED3D_TSS_TEXTURE_TRANSFORM_FLAGS] && !draw->layout)
        xddm_stream_transform(stream, XDDM_TRANSFORM_TEXTURE + stage, &draw->vs_constants->texture_matrices[stage]._11);
}

static void apply_hardware_wraps(const struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    unsigned int i;

    for (i = 0; i < XDDM_VERTEX_WRAPS; ++i)
        xddm_stream_render_state(stream, D3DRS_WRAP0 + i, draw->state->render_states[WINED3D_RS_WRAP0 + i]);
}

static void apply_stages(struct xddm_draw_state *draw, struct xddm_stream *stream, unsigned int count)
{
    unsigned int i;

    for (i = 0; i < count; ++i)
    {
        apply_stage(draw, stream, i);
        if (!draw->textures[i].id)
            continue;
        if (draw->setup.hardware)
            apply_hardware_coordinates(draw, stream, i);
        else
            apply_software_coordinates(draw, stream, i);
    }
    if (draw->setup.hardware)
        apply_hardware_wraps(draw, stream);
    if (count < min(draw->caps->MaxTextureBlendStages, WINED3D_MAX_FFP_TEXTURES))
    {
        xddm_stream_stage_state(stream, count, D3DTSS_COLOROP, WINED3D_TOP_DISABLE);
        xddm_stream_stage_state(stream, count, D3DTSS_ALPHAOP, WINED3D_TOP_DISABLE);
    }
}

static void apply_constant_bank(struct xddm_stream *stream, enum xddm_constants bank, const DWORD *used,
        const DWORD *defined, unsigned int count, const void *values, unsigned int size)
{
    unsigned int first, i = 0;

    while (i < count)
    {
        first = i;
        while (i < count && (used[i / 32] & ~defined[i / 32] & (1u << (i % 32))))
            ++i;
        if (i > first)
            xddm_stream_constants(stream, bank, first, (const BYTE *)values + first * size, i - first);
        else
            ++i;
    }
}

static void forget_defined_constants(struct xddm_stream *stream, enum xddm_constants bank, const DWORD *defined,
        unsigned int count)
{
    unsigned int i;

    for (i = 0; i < count; ++i)
        if (defined[i / 32] & (1u << (i % 32)))
            xddm_stream_forget_constant(stream, bank, i);
}

static void apply_shader(struct xddm_stream *stream, enum xddm_shader_type type, const struct xddm_shader_info *shader,
        const struct wined3d_vec4 *floats, const struct wined3d_ivec4 *integers, const BOOL *booleans)
{
    static const enum xddm_constants banks[XDDM_SHADER_TYPES][3] =
    {
        { XDDM_PIXEL_FLOATS, XDDM_PIXEL_INTEGERS, XDDM_PIXEL_BOOLEANS },
        { XDDM_VERTEX_FLOATS, XDDM_VERTEX_INTEGERS, XDDM_VERTEX_BOOLEANS },
    };
    const DWORD used[] = { shader->integers, shader->booleans };
    const DWORD defined[] = { shader->defined_integers, shader->defined_booleans };
    BOOL values[XDDM_FLOW_CONSTANTS] = { 0 };
    unsigned int i;

    if (xddm_stream_shader(stream, type, shader->handle))
    {
        forget_defined_constants(stream, banks[type][0], shader->defined, shader->constant_count);
        forget_defined_constants(stream, banks[type][1], &defined[0], XDDM_FLOW_CONSTANTS);
        forget_defined_constants(stream, banks[type][2], &defined[1], XDDM_FLOW_CONSTANTS);
    }
    apply_constant_bank(stream, banks[type][0], shader->used, shader->defined, shader->constant_count,
            floats, sizeof(*floats));
    if (used[0])
        apply_constant_bank(stream, banks[type][1], &used[0], &defined[0], XDDM_FLOW_CONSTANTS,
                integers, sizeof(*integers));
    if (!used[1])
        return;
    for (i = 0; i < XDDM_FLOW_CONSTANTS; ++i)
        values[i] = !!booleans[i];
    apply_constant_bank(stream, banks[type][2], &used[1], &defined[1], XDDM_FLOW_CONSTANTS, values, sizeof(*values));
}

static void apply_pixel_program(struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    const struct xddm_shader_info *pixel = draw->pixel;
    unsigned int i;

    apply_shader(stream, XDDM_PIXEL_SHADER, pixel, draw->pixel_constants, draw->pixel_integers, draw->pixel_booleans);
    for (i = 0; i < XDDM_STAGES; ++i)
    {
        if (!(pixel->samplers & (1u << i)))
            continue;
        xddm_stream_stage_state(stream, i, XDDM_TSS_TEXTUREMAP, draw->textures[i].id);
        if (i < WINED3D_MAX_FFP_TEXTURES)
            apply_bump_states(draw, stream, i);
        apply_pixel_sampler(draw, stream, i);
    }
    for (i = 0; i < WINED3D_MAX_FFP_TEXTURES && pixel->coordinates >> i; ++i)
    {
        if (draw->setup.hardware)
            apply_hardware_coordinates(draw, stream, i);
        else
            apply_software_coordinates(draw, stream, i);
    }
    if (draw->setup.hardware)
        apply_hardware_wraps(draw, stream);
}

static void apply_vertex_textures(const struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    const struct wined3d_sampler *sampler;
    struct wined3d_sampler_desc desc;
    unsigned int i;

    for (i = 0; i < XDDM_VERTEX_STAGES; ++i)
    {
        if (!(draw->vertex->samplers & (1u << i)))
            continue;
        xddm_stream_stage_state(stream, XDDM_VERTEX_STAGE + i, XDDM_TSS_TEXTUREMAP, draw->vertex_textures[i].id);
        if (!draw->vertex_textures[i].id || !(sampler = draw->state->sampler[WINED3D_SHADER_TYPE_VERTEX][i]))
            continue;
        desc = sampler->desc;
        desc.max_anisotropy = 1;
        apply_sampler(draw, stream, XDDM_VERTEX_STAGE + i, &desc, &draw->vertex_textures[i]);
    }
}

static void apply_light(struct xddm_stream *stream, unsigned int index, DWORD type,
        const struct wined3d_light_constants *constants)
{
    struct xddm_light light;

    memset(&light, 0, sizeof(light));
    light.type = type;
    memcpy(light.diffuse, &constants->diffuse, sizeof(light.diffuse));
    memcpy(light.specular, &constants->specular, sizeof(light.specular));
    memcpy(light.ambient, &constants->ambient, sizeof(light.ambient));
    if (type == D3DLIGHT_DIRECTIONAL)
    {
        light.direction[0] = -constants->direction.x;
        light.direction[1] = -constants->direction.y;
        light.direction[2] = -constants->direction.z;
    }
    else
    {
        memcpy(light.position, &constants->position, sizeof(light.position));
        light.range = constants->range;
        light.attenuation[0] = constants->const_att;
        light.attenuation[1] = constants->linear_att;
        light.attenuation[2] = constants->quad_att;
    }
    if (type == D3DLIGHT_SPOT)
    {
        memcpy(light.direction, &constants->direction, sizeof(light.direction));
        light.falloff = constants->falloff;
        light.theta = 2.0f * acosf(min(max(constants->cos_half_theta, -1.0f), 1.0f));
        light.phi = 2.0f * acosf(min(max(constants->cos_half_phi, -1.0f), 1.0f));
    }
    xddm_stream_light(stream, index, &light);
}

static void apply_lights(const struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    const struct wined3d_ffp_vs_settings *settings = &draw->settings;
    unsigned int i, points, spots, count;
    DWORD type;

    points = settings->point_light_count;
    spots = points + settings->spot_light_count;
    count = spots + settings->directional_light_count;
    for (i = 0; i < count; ++i)
    {
        type = i < points ? D3DLIGHT_POINT : i < spots ? D3DLIGHT_SPOT : D3DLIGHT_DIRECTIONAL;
        apply_light(stream, i, type, &draw->vs_constants->light.lights[i]);
    }
    for (; i < XDDM_LIGHTS; ++i)
        xddm_stream_light(stream, i, NULL);
}

static void apply_clip_planes(const struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    DWORD planes = draw->state->extra_vs_args.clip_planes;
    unsigned int i;

    for (i = 0; i < XDDM_CLIP_PLANES; ++i)
        if (planes & (1u << i))
            xddm_stream_clip_plane(stream, i, &draw->vs_constants->clip_planes[i].x);
    xddm_stream_render_state(stream, D3DRS_CLIPPLANEENABLE, planes);
}

static void apply_patches(const struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    static const union { float f; DWORD d; } one = { 1.0f };

    if (draw->level < 8 || !(draw->caps->DevCaps & (D3DDEVCAPS_RTPATCHES | D3DDEVCAPS_NPATCHES)))
        return;
    if (draw->setup.hardware)
        apply_states(stream, draw, patch_render_states, ARRAY_SIZE(patch_render_states));
    else
        xddm_stream_render_state(stream, WINED3D_RS_PATCHSEGMENTS, one.d);
}

static void apply_hardware_transform(const struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    static const float identity[16] =
    {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    const struct wined3d_ffp_vs_constants *constants = draw->vs_constants;
    unsigned int i;

    xddm_stream_transform(stream, XDDM_TRANSFORM_VIEW, identity);
    xddm_stream_transform(stream, XDDM_TRANSFORM_PROJECTION, &constants->projection_matrix._11);
    for (i = 0; i <= draw->settings.vertexblends; ++i)
        xddm_stream_transform(stream, XDDM_TRANSFORM_WORLD + i, &constants->modelview.modelview_matrices[i]._11);
    apply_clip_planes(draw, stream);
    apply_states(stream, draw, hardware_render_states, ARRAY_SIZE(hardware_render_states));
    if (draw->settings.lighting)
    {
        xddm_stream_material(stream, &constants->material.diffuse.r);
        apply_lights(draw, stream);
    }
}

static void apply_shaded_transform(const struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    if (draw->layout)
    {
        xddm_stream_render_state(stream, D3DRS_CLIPPING, draw->state->render_states[WINED3D_RS_CLIPPING]);
        apply_clip_planes(draw, stream);
    }
    else
    {
        xddm_stream_render_state(stream, D3DRS_CLIPPING, FALSE);
        xddm_stream_render_state(stream, D3DRS_CLIPPLANEENABLE, 0);
    }
    xddm_stream_render_state(stream, D3DRS_LIGHTING, FALSE);
    xddm_stream_render_state(stream, D3DRS_VERTEXBLEND, 0);
    xddm_stream_render_state(stream, D3DRS_FOGVERTEXMODE, WINED3D_FOG_NONE);
    xddm_stream_render_state(stream, D3DRS_RANGEFOGENABLE, FALSE);
    if (draw->level >= 8)
        xddm_stream_render_state(stream, D3DRS_POINTSCALEENABLE, FALSE);
}

static enum wined3d_ffp_ps_fog_mode fog_function(DWORD mode)
{
    switch (mode)
    {
        case WINED3D_FOG_EXP: return WINED3D_FFP_PS_FOG_EXP;
        case WINED3D_FOG_EXP2: return WINED3D_FFP_PS_FOG_EXP2;
        default: return WINED3D_FFP_PS_FOG_LINEAR;
    }
}

static void apply_fog(struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    DWORD table = draw->state->render_states[WINED3D_RS_FOGTABLEMODE];
    BOOL has_table = !!(draw->caps->RasterCaps & D3DPRASTERCAPS_FOGTABLE);

    draw->setup.fog_function = WINED3D_FFP_PS_FOG_OFF;
    if (draw->state->render_states[WINED3D_RS_FOGENABLE])
    {
        if (table != WINED3D_FOG_NONE)
        {
            if (!has_table)
                draw->setup.fog_function = fog_function(table);
        }
        else if (draw->program)
        {
            draw->setup.shaded_fog = TRUE;
        }
        else if (draw->settings.fog_mode >= WINED3D_FFP_VS_FOG_DEPTH)
        {
            draw->setup.fog_function = draw->settings.vertex_fog ? draw->settings.vertex_fog
                    : WINED3D_FFP_PS_FOG_LINEAR;
        }
    }
    xddm_stream_render_state(stream, D3DRS_FOGTABLEMODE, has_table ? table : WINED3D_FOG_NONE);
    if (draw->setup.hardware && !draw->layout && table != WINED3D_FOG_NONE && !has_table)
        xddm_stream_render_state(stream, D3DRS_FOGVERTEXMODE, table);
}

static void apply_depth(const struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    const unsigned int *states = draw->state->render_states;
    DWORD enable = states[WINED3D_RS_ZENABLE], bias = states[WINED3D_RS_DEPTHBIAS];
    float scaled;

    if (!draw->depth)
        enable = WINED3D_ZB_FALSE;
    else if (enable == WINED3D_ZB_USEW && !(draw->caps->RasterCaps & D3DPRASTERCAPS_WBUFFER))
        enable = WINED3D_ZB_TRUE;
    xddm_stream_render_state(stream, D3DRS_ZENABLE, enable);
    xddm_stream_render_state(stream, D3DRS_STENCILENABLE, draw->depth ? states[WINED3D_RS_STENCILENABLE] : FALSE);
    if (draw->level >= 9)
    {
        xddm_stream_render_state(stream, D3DRS_DEPTHBIAS,
                bias > XDDM_MAX_ZBIAS ? bias : float_bits((float)bias / -65536.0f));
        return;
    }
    if (bias > XDDM_MAX_ZBIAS)
    {
        scaled = bits_float(bias) * -65536.0f;
        bias = scaled > 0.0f ? (DWORD)(min(scaled, (float)XDDM_MAX_ZBIAS) + 0.5f) : 0;
    }
    xddm_stream_render_state(stream, XDDM_RS_ZBIAS, bias);
}

static void apply_blending(const struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    const unsigned int *states = draw->state->render_states;
    BOOL has_mask = draw->level >= 8 && (draw->caps->PrimitiveMiscCaps & D3DPMISCCAPS_COLORWRITEENABLE);
    BOOL hidden = !has_mask && !(states[WINED3D_RS_COLORWRITEENABLE] & 0xf);

    if (has_mask)
        xddm_stream_render_state(stream, D3DRS_COLORWRITEENABLE, states[WINED3D_RS_COLORWRITEENABLE]);
    xddm_stream_render_state(stream, D3DRS_ALPHABLENDENABLE, hidden ? TRUE : states[WINED3D_RS_ALPHABLENDENABLE]);
    xddm_stream_render_state(stream, D3DRS_SRCBLEND, hidden ? WINED3D_BLEND_ZERO : states[WINED3D_RS_SRCBLEND]);
    xddm_stream_render_state(stream, D3DRS_DESTBLEND, hidden ? WINED3D_BLEND_ONE : states[WINED3D_RS_DESTBLEND]);
}

static void apply_viewport(struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    const struct wined3d_extra_vs_args *args = &draw->state->extra_vs_args;
    const struct wined3d_viewport *viewport = &draw->state->viewports[0];
    struct xddm_vertex_setup *setup = &draw->setup;
    const D3DCAPS9 *caps = draw->caps;
    RECT rect;

    rect.left = min(max((LONG)viewport->x, 0), draw->width);
    rect.top = min(max((LONG)viewport->y, 0), draw->height);
    rect.right = min(max((LONG)(viewport->x + viewport->width), rect.left), draw->width);
    rect.bottom = min(max((LONG)(viewport->y + viewport->height), rect.top), draw->height);
    xddm_stream_viewport(stream, &rect);
    xddm_stream_depth_range(stream, viewport->min_z, viewport->max_z);
    xddm_stream_w_range(stream, args->w_near, args->w_far);

    setup->viewport = *viewport;
    if (caps->GuardBandLeft < 0.0f && caps->GuardBandTop < 0.0f
            && caps->GuardBandRight > 0.0f && caps->GuardBandBottom > 0.0f)
    {
        setup->guard_band[0] = caps->GuardBandLeft;
        setup->guard_band[1] = caps->GuardBandTop;
        setup->guard_band[2] = caps->GuardBandRight;
        setup->guard_band[3] = caps->GuardBandBottom;
        return;
    }
    if (draw->settings.transformed && !draw->state->render_states[WINED3D_RS_CLIPPING])
    {
        rect.left = rect.top = 0;
        rect.right = draw->width;
        rect.bottom = draw->height;
    }
    setup->guard_band[0] = rect.left;
    setup->guard_band[1] = rect.top;
    setup->guard_band[2] = rect.right;
    setup->guard_band[3] = rect.bottom;
}

static void apply_targets(const struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    unsigned int i;

    xddm_stream_targets(stream, draw->colour, draw->depth);
    if (draw->level < 9)
        return;
    for (i = 1; i < min(draw->caps->NumSimultaneousRTs, XDDM_TARGETS); ++i)
        xddm_stream_extra_target(stream, i, draw->extra_targets[i - 1]);
}

static void apply_scissor(const struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    const RECT *source = &draw->state->scissor_rects[0];
    RECT rect;

    if (draw->level < 9 || !draw->state->render_states[WINED3D_RS_SCISSORTESTENABLE])
        return;
    rect.left = min(max(source->left, 0), draw->width);
    rect.top = min(max(source->top, 0), draw->height);
    rect.right = min(max(source->right, rect.left), draw->width);
    rect.bottom = min(max(source->bottom, rect.top), draw->height);
    xddm_stream_scissor(stream, &rect);
}

void xddm_state_apply(struct xddm_draw_state *draw, struct xddm_stream *stream)
{
    const struct wined3d_state *state = draw->state;
    struct xddm_vertex_setup *setup = &draw->setup;
    unsigned int stage_count = count_stages(draw);

    wined3d_ffp_get_vs_settings(state, draw->stream_info, draw->d3d_info, &draw->settings);
    memset(setup, 0, sizeof(*setup));
    setup->settings = &draw->settings;
    setup->constants = draw->vs_constants;
    setup->fog = &draw->ps_constants->fog;
    setup->stream_info = draw->stream_info;
    setup->clip_planes = state->extra_vs_args.clip_planes;
    setup->legacy_lighting = draw->legacy_lighting;
    setup->flat = state->render_states[WINED3D_RS_SHADEMODE] == WINED3D_SHADE_FLAT;
    setup->program = draw->program;
    setup->layout = draw->layout;
    setup->instance = draw->instance;
    setup->float_constants = draw->float_constants;
    setup->integer_constants = draw->integer_constants;
    setup->boolean_constants = draw->boolean_constants;
    setup->vertex_textures = draw->vertex_samples;
    setup->point_size = draw->level >= 8 && draw->caps->MaxPointSize > 1.0f && (draw->caps->FVFCaps & D3DFVFCAPS_PSIZE);
    setup->hardware = use_hardware_transform(draw, stage_count);

    apply_targets(draw, stream);
    apply_viewport(draw, stream);
    apply_scissor(draw, stream);
    apply_states(stream, draw, plain_render_states, ARRAY_SIZE(plain_render_states));
    xddm_stream_render_state(stream, XDDM_RS_TEXTUREPERSPECTIVE, TRUE);
    xddm_stream_render_state(stream, XDDM_RS_COLORKEYENABLE,
            state->render_states[WINED3D_RS_COLORKEYENABLE] && draw->textures[0].id && draw->textures[0].colour_key);
    apply_depth(draw, stream);
    apply_blending(draw, stream);
    if (setup->hardware && !setup->layout)
        apply_hardware_transform(draw, stream);
    else
        apply_shaded_transform(draw, stream);
    apply_patches(draw, stream);
    if (draw->vertex)
    {
        apply_shader(stream, XDDM_VERTEX_SHADER, draw->vertex, draw->float_constants, draw->integer_constants,
                draw->boolean_constants);
        apply_vertex_textures(draw, stream);
    }
    else if (draw->level >= 9 && draw->caps->VertexShaderVersion & 0xffff)
        xddm_stream_shader(stream, XDDM_VERTEX_SHADER, 0);
    apply_fog(draw, stream);
    if (draw->pixel)
    {
        apply_pixel_program(draw, stream);
        return;
    }
    if (draw->level >= 8 && draw->caps->PixelShaderVersion & 0xffff)
        xddm_stream_shader(stream, XDDM_PIXEL_SHADER, 0);
    apply_stages(draw, stream, stage_count);
}
