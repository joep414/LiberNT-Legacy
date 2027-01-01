/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D states reach an XDDM display driver in the terms of its driver level
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/xddm_state.c"
#include "dll/directx/wine/wined3d/xddm_program.h"
#include <d3dhal.h>
#include <hostcheck.h>

#define UNSET 0xcdcdcdcd

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *file, const char *function, const int line, const char *format, ...) { return 0; }

static struct wined3d_ffp_vs_settings fake_settings;

void wined3d_ffp_get_vs_settings(const struct wined3d_state *state, const struct wined3d_stream_info *si,
        const struct wined3d_d3d_info *d3d_info, struct wined3d_ffp_vs_settings *settings)
{
    *settings = fake_settings;
}

static struct
{
    DWORD render[256], stage[261][64];
    DWORD colour, depth;
    float world[4][16], view[16], projection[16], texture[8][16];
    float w_range[2], z_range[2];
    RECT viewport;
    unsigned int lights_on, commands, bytes;
    D3DLIGHT7 light[8];
    float material[17];
    DWORD pixel_shader;
    float pixel_constants[32][4];
    unsigned int constants_sent;
    DWORD targets[4], vertex_shader, sent[6][256][4], sent_count[6];
    RECT scissor;
}
Card;

static HRESULT submit(void *owner, const struct xddm_batch *batch, DWORD *error)
{
    const BYTE *p = batch->commands + batch->command_offset, *end = p + batch->command_size;
    unsigned int i, count;

    Card.bytes += batch->command_size;
    while (p < end)
    {
        const D3DHAL_DP2COMMAND *command = (const D3DHAL_DP2COMMAND *)p;

        Card.commands++;
        count = command->wStateCount;
        p += sizeof(*command);
        for (i = 0; i < count; ++i)
        {
            switch (command->bCommand)
            {
                case D3DDP2OP_RENDERSTATE:
                    Card.render[((const DWORD *)p)[0]] = ((const DWORD *)p)[1];
                    p += 8;
                    break;
                case D3DDP2OP_TEXTURESTAGESTATE:
                    Card.stage[((const WORD *)p)[0]][((const WORD *)p)[1]] = ((const DWORD *)p)[1];
                    p += 8;
                    break;
                case D3DDP2OP_SETRENDERTARGET:
                    Card.colour = ((const DWORD *)p)[0];
                    Card.depth = ((const DWORD *)p)[1];
                    p += 8;
                    break;
                case D3DDP2OP_VIEWPORTINFO:
                    memcpy(&Card.viewport, p, 16);
                    p += 16;
                    break;
                case D3DDP2OP_ZRANGE:
                    memcpy(Card.z_range, p, 8);
                    p += 8;
                    break;
                case D3DDP2OP_WINFO:
                    memcpy(Card.w_range, p, 8);
                    p += 8;
                    break;
                case D3DDP2OP_SETTRANSFORM:
                {
                    DWORD type = *(const DWORD *)p;
                    float *matrix = type == 2 ? Card.view : type == 3 ? Card.projection
                            : type >= 16 && type < 24 ? Card.texture[type - 16]
                            : type == 1 ? Card.world[0] : type >= 4 && type < 7 ? Card.world[type - 3] : NULL;

                    HOST_CHECK_MSG(matrix != NULL, "transform %u\n", (unsigned)type);
                    if (matrix)
                        memcpy(matrix, p + 4, 64);
                    p += 68;
                    break;
                }
                case D3DDP2OP_SETMATERIAL:
                    memcpy(Card.material, p, 68);
                    p += 68;
                    break;
                case D3DDP2OP_CREATELIGHT:
                    p += 4;
                    break;
                case D3DDP2OP_SETCLIPPLANE:
                    p += 20;
                    break;
                case D3DDP2OP_SETLIGHT:
                {
                    DWORD index = ((const DWORD *)p)[0], type = ((const DWORD *)p)[1];

                    p += 8;
                    if (type == D3DHAL_SETLIGHT_ENABLE)
                        Card.lights_on |= 1u << index;
                    else if (type == D3DHAL_SETLIGHT_DISABLE)
                        Card.lights_on &= ~(1u << index);
                    else
                    {
                        memcpy(&Card.light[index], p, sizeof(D3DLIGHT7));
                        p += sizeof(D3DLIGHT7);
                    }
                    break;
                }
                case D3DDP2OP_SETPIXELSHADER:
                    Card.pixel_shader = *(const DWORD *)p;
                    p += 4;
                    break;
                case D3DDP2OP_SETPIXELSHADERCONST:
                {
                    DWORD first = ((const DWORD *)p)[0], number = ((const DWORD *)p)[1];

                    HOST_CHECK(first < 32 && number <= 32 - first);
                    memcpy(Card.pixel_constants[first], p + 8, number * 16);
                    Card.constants_sent += number;
                    p += 8 + number * 16;
                    break;
                }
                case D3DDP2OP_SETRENDERTARGET2:
                    Card.targets[((const DWORD *)p)[0]] = ((const DWORD *)p)[1];
                    p += 8;
                    break;
                case D3DDP2OP_SETDEPTHSTENCIL:
                    Card.depth = *(const DWORD *)p;
                    p += 4;
                    break;
                case D3DDP2OP_SETSCISSORRECT:
                    memcpy(&Card.scissor, p, 16);
                    p += 16;
                    break;
                case D3DDP2OP_SETVERTEXSHADERFUNC:
                    Card.vertex_shader = *(const DWORD *)p;
                    p += 4;
                    break;
                case D3DDP2OP_SETVERTEXSHADERCONST:
                case D3DDP2OP_SETVERTEXSHADERCONSTI:
                case D3DDP2OP_SETVERTEXSHADERCONSTB:
                case D3DDP2OP_SETPIXELSHADERCONSTI:
                case D3DDP2OP_SETPIXELSHADERCONSTB:
                {
                    DWORD first = ((const DWORD *)p)[0], number = ((const DWORD *)p)[1], k;
                    BOOL booleans = command->bCommand == D3DDP2OP_SETVERTEXSHADERCONSTB || command->bCommand == D3DDP2OP_SETPIXELSHADERCONSTB;
                    unsigned int bank = command->bCommand == D3DDP2OP_SETVERTEXSHADERCONST ? 0 : command->bCommand == D3DDP2OP_SETVERTEXSHADERCONSTI ? 1
                            : command->bCommand == D3DDP2OP_SETVERTEXSHADERCONSTB ? 2 : command->bCommand == D3DDP2OP_SETPIXELSHADERCONSTI ? 3 : 4;

                    HOST_CHECK(first < 256 && number <= 256 - first);
                    p += 8;
                    for (k = 0; k < number; ++k, p += booleans ? 4 : 16)
                        memcpy(Card.sent[bank][first + k], p, booleans ? 4 : 16);
                    Card.sent_count[bank] += number;
                    break;
                }
                default:
                    HOST_CHECK_MSG(FALSE, "command %u\n", command->bCommand);
                    return E_FAIL;
            }
        }
    }
    return S_OK;
}

static BYTE commands[0x8000], vertices[0x1000];
static struct xddm_stream Stream;
static struct wined3d_state State;
static struct wined3d_d3d_info Info;
static struct wined3d_stream_info Streams;
static struct wined3d_ffp_vs_constants Vs;
static struct wined3d_ffp_ps_constants Ps;
static struct wined3d_sampler Sampler[8];
static D3DCAPS9 Caps;
static struct xddm_draw_state Draw;

static DWORD bits(float value)
{
    DWORD result;

    memcpy(&result, &value, sizeof(result));
    return result;
}

static void identity(struct wined3d_matrix *matrix)
{
    memset(matrix, 0, sizeof(*matrix));
    matrix->_11 = matrix->_22 = matrix->_33 = matrix->_44 = 1.0f;
}

static DWORD OutputMask[XDDM_OUTPUT_COUNT];
static const struct xddm_program *Program = (const struct xddm_program *)&OutputMask;
static struct xddm_shader_info Pixel, Vertex;
static struct wined3d_vec4 PixelConstants[XDDM_PIXEL_CONSTANTS];

DWORD xddm_program_output(const struct xddm_program *program, enum xddm_output output)
{
    HOST_CHECK(program == Program);
    return OutputMask[output];
}

static void reset(void)
{
    unsigned int i;
    DWORD *rs = (DWORD *)State.render_states;

    memset(&Card, 0xcd, sizeof(Card));
    Card.lights_on = Card.commands = Card.bytes = Card.constants_sent = 0;
    memset(Card.sent_count, 0, sizeof(Card.sent_count));
    memset(OutputMask, 0, sizeof(OutputMask));
    memset(&Pixel, 0, sizeof(Pixel));
    memset(&State, 0, sizeof(State));
    memset(&Info, 0, sizeof(Info));
    memset(&Streams, 0, sizeof(Streams));
    memset(&Vs, 0, sizeof(Vs));
    memset(&Ps, 0, sizeof(Ps));
    memset(&Caps, 0, sizeof(Caps));
    memset(&Draw, 0, sizeof(Draw));
    memset(&fake_settings, 0, sizeof(fake_settings));
    memset(Sampler, 0, sizeof(Sampler));

    rs[WINED3D_RS_ZENABLE] = WINED3D_ZB_TRUE;
    rs[WINED3D_RS_ZWRITEENABLE] = TRUE;
    rs[WINED3D_RS_ZFUNC] = WINED3D_CMP_LESSEQUAL;
    rs[WINED3D_RS_FILLMODE] = WINED3D_FILL_SOLID;
    rs[WINED3D_RS_SHADEMODE] = WINED3D_SHADE_GOURAUD;
    rs[WINED3D_RS_SRCBLEND] = WINED3D_BLEND_ONE;
    rs[WINED3D_RS_DESTBLEND] = WINED3D_BLEND_ZERO;
    rs[WINED3D_RS_CULLMODE] = WINED3D_CULL_BACK;
    rs[WINED3D_RS_ALPHAFUNC] = WINED3D_CMP_ALWAYS;
    rs[WINED3D_RS_CLIPPING] = TRUE;
    rs[WINED3D_RS_LIGHTING] = TRUE;
    rs[WINED3D_RS_COLORWRITEENABLE] = 0xf;
    State.viewport_count = 1;
    State.viewports[0].x = 10;
    State.viewports[0].y = 20;
    State.viewports[0].width = 100;
    State.viewports[0].height = 50;
    State.viewports[0].min_z = 0.25f;
    State.viewports[0].max_z = 0.75f;
    State.extra_vs_args.w_far = 1.0f;
    for (i = 0; i < 8; ++i)
    {
        State.texture_states[i][WINED3D_TSS_COLOR_OP] = i ? WINED3D_TOP_DISABLE : WINED3D_TOP_MODULATE;
        State.texture_states[i][WINED3D_TSS_COLOR_ARG1] = WINED3DTA_TEXTURE;
        State.texture_states[i][WINED3D_TSS_COLOR_ARG2] = WINED3DTA_CURRENT;
        State.texture_states[i][WINED3D_TSS_ALPHA_OP] = i ? WINED3D_TOP_DISABLE : WINED3D_TOP_SELECT_ARG1;
        State.texture_states[i][WINED3D_TSS_ALPHA_ARG1] = WINED3DTA_TEXTURE;
        State.texture_states[i][WINED3D_TSS_ALPHA_ARG2] = WINED3DTA_CURRENT;
        State.texture_states[i][WINED3D_TSS_TEXCOORD_INDEX] = i;
        State.sampler[WINED3D_SHADER_TYPE_PIXEL][i] = &Sampler[i];
        Sampler[i].desc.address_u = WINED3D_TADDRESS_WRAP;
        Sampler[i].desc.address_v = WINED3D_TADDRESS_CLAMP;
        Sampler[i].desc.address_w = WINED3D_TADDRESS_MIRROR;
        Sampler[i].desc.mag_filter = WINED3D_TEXF_LINEAR;
        Sampler[i].desc.min_filter = WINED3D_TEXF_POINT;
        Sampler[i].desc.mip_filter = WINED3D_TEXF_LINEAR;
        Sampler[i].desc.max_anisotropy = 1;
        identity(&Vs.texture_matrices[i]);
    }
    identity(&Vs.projection_matrix);
    identity(&Vs.modelview.not_blended.modelview_matrix);
    Caps.MaxTextureBlendStages = 8;
    Caps.MaxSimultaneousTextures = 8;
    Caps.MaxActiveLights = 8;
    Caps.MaxUserClipPlanes = 6;
    Caps.RasterCaps = D3DPRASTERCAPS_ZBIAS;
    Caps.TextureFilterCaps = D3DPTFILTERCAPS_MINFANISOTROPIC | D3DPTFILTERCAPS_MAGFANISOTROPIC;

    Draw.state = &State;
    Draw.d3d_info = &Info;
    Draw.stream_info = &Streams;
    Draw.vs_constants = &Vs;
    Draw.ps_constants = &Ps;
    Draw.caps = &Caps;
    Draw.level = 7;
    Draw.colour = 3;
    Draw.depth = 4;
    Draw.width = 640;
    Draw.height = 480;
    Draw.textures[0].id = 9;
    Draw.textures[0].components = 2;
    Draw.textures[0].mipmapped = TRUE;
    xddm_stream_init(&Stream, commands, sizeof(commands), vertices, sizeof(vertices), submit, NULL);
}

static void apply(void)
{
    xddm_state_apply(&Draw, &Stream);
    HOST_CHECK(SUCCEEDED(xddm_stream_flush(&Stream)));
}

static void test_basic_states(void)
{
    reset();
    State.render_states[WINED3D_RS_DITHERENABLE] = TRUE;
    State.render_states[WINED3D_RS_TEXTUREFACTOR] = 0x11223344;
    State.render_states[WINED3D_RS_ALPHAREF] = 0x80;
    State.render_states[WINED3D_RS_FOGCOLOR] = 0x445566;
    apply();
    HOST_CHECK(Card.colour == 3 && Card.depth == 4);
    HOST_CHECK(Card.viewport.left == 10 && Card.viewport.top == 20);
    HOST_CHECK(Card.viewport.right == 100 && Card.viewport.bottom == 50);
    HOST_CHECK(Card.z_range[0] == 0.25f && Card.z_range[1] == 0.75f);
    HOST_CHECK(Card.render[D3DRS_ZENABLE] == 1);
    HOST_CHECK(Card.render[D3DRS_ZFUNC] == WINED3D_CMP_LESSEQUAL);
    HOST_CHECK(Card.render[D3DRS_CULLMODE] == WINED3D_CULL_BACK);
    HOST_CHECK(Card.render[D3DRS_DITHERENABLE] == TRUE);
    HOST_CHECK(Card.render[D3DRS_TEXTUREFACTOR] == 0x11223344);
    HOST_CHECK(Card.render[D3DRS_ALPHAREF] == 0x80);
    HOST_CHECK(Card.render[D3DRS_FOGCOLOR] == 0x445566);
    HOST_CHECK(Card.render[4] == TRUE);
    HOST_CHECK(Card.render[D3DRS_LIGHTING] == FALSE);
    HOST_CHECK(Card.render[D3DRS_CLIPPING] == FALSE);
    HOST_CHECK(Card.render[D3DRS_CLIPPLANEENABLE] == 0);
    HOST_CHECK(Card.render[D3DRS_VERTEXBLEND] == 0);
    HOST_CHECK(Draw.setup.hardware == FALSE);
    HOST_CHECK(Card.render[D3DRS_COLORWRITEENABLE] == UNSET);
    HOST_CHECK(Card.render[D3DRS_BLENDOP] == UNSET);
    HOST_CHECK(Card.render[D3DRS_POINTSIZE] == UNSET);

    Card.bytes = 0;
    apply();
    HOST_CHECK(Card.bytes == 0);
}

static void test_no_depth_buffer(void)
{
    reset();
    State.render_states[WINED3D_RS_STENCILENABLE] = TRUE;
    Draw.depth = 0;
    apply();
    HOST_CHECK(Card.depth == 0);
    HOST_CHECK(Card.render[D3DRS_ZENABLE] == 0);
    HOST_CHECK(Card.render[D3DRS_STENCILENABLE] == 0);
}

static void test_w_buffer(void)
{
    reset();
    State.render_states[WINED3D_RS_ZENABLE] = WINED3D_ZB_USEW;
    State.extra_vs_args.w_near = 2.0f;
    State.extra_vs_args.w_far = 300.0f;
    apply();
    HOST_CHECK(Card.render[D3DRS_ZENABLE] == WINED3D_ZB_TRUE);
    Caps.RasterCaps |= D3DPRASTERCAPS_WBUFFER;
    apply();
    HOST_CHECK(Card.render[D3DRS_ZENABLE] == WINED3D_ZB_USEW);
    HOST_CHECK(Card.w_range[0] == 2.0f && Card.w_range[1] == 300.0f);
}

static void test_depth_bias(void)
{
    reset();
    State.render_states[WINED3D_RS_DEPTHBIAS] = 5;
    apply();
    HOST_CHECK(Card.render[47] == 5);
    State.render_states[WINED3D_RS_DEPTHBIAS] = bits(-3.0f / 65536.0f);
    apply();
    HOST_CHECK(Card.render[47] == 3);
    State.render_states[WINED3D_RS_DEPTHBIAS] = bits(-0.5f);
    apply();
    HOST_CHECK(Card.render[47] == 16);
    State.render_states[WINED3D_RS_DEPTHBIAS] = bits(0.5f);
    apply();
    HOST_CHECK(Card.render[47] == 0);
}

static void test_colour_mask(void)
{
    reset();
    State.render_states[WINED3D_RS_COLORWRITEENABLE] = 0;
    apply();
    HOST_CHECK(Card.render[D3DRS_ALPHABLENDENABLE] == TRUE);
    HOST_CHECK(Card.render[D3DRS_SRCBLEND] == WINED3D_BLEND_ZERO);
    HOST_CHECK(Card.render[D3DRS_DESTBLEND] == WINED3D_BLEND_ONE);
    State.render_states[WINED3D_RS_COLORWRITEENABLE] = 0xf;
    apply();
    HOST_CHECK(Card.render[D3DRS_ALPHABLENDENABLE] == FALSE);
    HOST_CHECK(Card.render[D3DRS_SRCBLEND] == WINED3D_BLEND_ONE);

    reset();
    Draw.level = 8;
    Caps.PrimitiveMiscCaps = D3DPMISCCAPS_COLORWRITEENABLE;
    State.render_states[WINED3D_RS_COLORWRITEENABLE] = 0;
    apply();
    HOST_CHECK(Card.render[D3DRS_COLORWRITEENABLE] == 0);
    HOST_CHECK(Card.render[D3DRS_ALPHABLENDENABLE] == FALSE);
}

static void test_stage_states(void)
{
    reset();
    State.texture_states[0][WINED3D_TSS_BUMPENV_MAT01] = bits(0.5f);
    State.texture_states[0][WINED3D_TSS_BUMPENV_LSCALE] = bits(2.0f);
    Sampler[0].desc.border_color[0] = 1.0f;
    Sampler[0].desc.border_color[3] = 0.5f;
    Sampler[0].desc.lod_bias = -1.5f;
    Sampler[0].desc.mip_base_level = 2;
    apply();
    HOST_CHECK(Card.stage[0][0] == 9);
    HOST_CHECK(Card.stage[0][D3DTSS_COLOROP] == WINED3D_TOP_MODULATE);
    HOST_CHECK(Card.stage[0][D3DTSS_COLORARG1] == WINED3DTA_TEXTURE);
    HOST_CHECK(Card.stage[0][D3DTSS_COLORARG2] == WINED3DTA_CURRENT);
    HOST_CHECK(Card.stage[0][D3DTSS_ALPHAOP] == WINED3D_TOP_SELECT_ARG1);
    HOST_CHECK(Card.stage[0][D3DTSS_BUMPENVMAT01] == bits(0.5f));
    HOST_CHECK(Card.stage[0][D3DTSS_BUMPENVLSCALE] == bits(2.0f));
    HOST_CHECK(Card.stage[0][13] == WINED3D_TADDRESS_WRAP);
    HOST_CHECK(Card.stage[0][14] == WINED3D_TADDRESS_CLAMP);
    HOST_CHECK(Card.stage[0][15] == 0x80ff0000);
    HOST_CHECK(Card.stage[0][16] == 2);
    HOST_CHECK(Card.stage[0][17] == 1);
    HOST_CHECK(Card.stage[0][18] == 3);
    HOST_CHECK(Card.stage[0][19] == bits(-1.5f));
    HOST_CHECK(Card.stage[0][20] == 2);
    HOST_CHECK(Card.stage[0][25] == UNSET);
    HOST_CHECK(Card.stage[0][D3DTSS_RESULTARG] == UNSET);
    HOST_CHECK(Card.stage[1][D3DTSS_COLOROP] == WINED3D_TOP_DISABLE);
    HOST_CHECK(Card.stage[1][D3DTSS_ALPHAOP] == WINED3D_TOP_DISABLE);
    HOST_CHECK(Card.stage[1][D3DTSS_COLORARG1] == UNSET);
    HOST_CHECK(Card.stage[2][D3DTSS_COLOROP] == UNSET);

    Sampler[0].desc.max_anisotropy = 4;
    Sampler[0].desc.min_filter = WINED3D_TEXF_LINEAR;
    Draw.textures[0].mipmapped = FALSE;
    apply();
    HOST_CHECK(Card.stage[0][16] == 5);
    HOST_CHECK(Card.stage[0][17] == 3);
    HOST_CHECK(Card.stage[0][18] == 1);
    HOST_CHECK(Card.stage[0][21] == 4);

    Caps.TextureFilterCaps = 0;
    apply();
    HOST_CHECK(Card.stage[0][16] == 2);
    HOST_CHECK(Card.stage[0][17] == 2);

    reset();
    Draw.level = 8;
    Sampler[0].desc.max_anisotropy = 4;
    apply();
    HOST_CHECK(Card.stage[0][16] == 3);
    HOST_CHECK(Card.stage[0][17] == 1);
    HOST_CHECK(Card.stage[0][18] == 2);
    HOST_CHECK(Card.stage[0][25] == WINED3D_TADDRESS_MIRROR);
    HOST_CHECK(Card.stage[0][D3DTSS_RESULTARG] == 0);
}

static void test_missing_texture(void)
{
    reset();
    Draw.textures[0].id = 0;
    apply();
    HOST_CHECK(Card.stage[0][0] == 0);
    HOST_CHECK(Card.stage[0][D3DTSS_COLOROP] == WINED3D_TOP_SELECT_ARG1);
    HOST_CHECK(Card.stage[0][D3DTSS_COLORARG1] == WINED3DTA_CURRENT);
    HOST_CHECK(Card.stage[0][D3DTSS_ALPHAOP] == WINED3D_TOP_SELECT_ARG1);
    HOST_CHECK(Card.stage[0][D3DTSS_ALPHAARG1] == WINED3DTA_CURRENT);
    HOST_CHECK(Draw.setup.texture_count == 0);

    State.texture_states[0][WINED3D_TSS_COLOR_OP] = WINED3D_TOP_SELECT_ARG2;
    State.texture_states[0][WINED3D_TSS_COLOR_ARG2] = WINED3DTA_TFACTOR;
    apply();
    HOST_CHECK(Card.stage[0][D3DTSS_COLOROP] == WINED3D_TOP_SELECT_ARG2);
    HOST_CHECK(Card.stage[0][D3DTSS_COLORARG2] == WINED3DTA_TFACTOR);
}

static void test_stage_limit(void)
{
    unsigned int i;

    reset();
    Caps.MaxTextureBlendStages = 2;
    for (i = 0; i < 4; ++i)
        State.texture_states[i][WINED3D_TSS_COLOR_OP] = WINED3D_TOP_SELECT_ARG2;
    apply();
    HOST_CHECK(Card.stage[1][D3DTSS_COLOROP] == WINED3D_TOP_SELECT_ARG2);
    HOST_CHECK(Card.stage[2][D3DTSS_COLOROP] == UNSET);
}

static void test_coordinates(void)
{
    reset();
    State.texture_states[1][WINED3D_TSS_COLOR_OP] = WINED3D_TOP_SELECT_ARG2;
    State.texture_states[2][WINED3D_TSS_COLOR_OP] = WINED3D_TOP_ADD;
    State.texture_states[2][WINED3D_TSS_TEXCOORD_INDEX] = 5;
    State.texture_states[2][WINED3D_TSS_TEXTURE_TRANSFORM_FLAGS] = WINED3D_TTFF_COUNT3 | WINED3D_TTFF_PROJECTED;
    State.render_states[WINED3D_RS_WRAP5] = 3;
    Draw.textures[2].id = 11;
    Draw.textures[2].components = 2;
    apply();
    HOST_CHECK(Draw.setup.texture_count == 2);
    HOST_CHECK(Draw.setup.textures[1].stage == 2 && Draw.setup.textures[1].components == 2);
    HOST_CHECK(Draw.setup.textures[1].projection == XDDM_PROJECTION_DIVIDE);
    HOST_CHECK(Draw.setup.textures[1].divisor == 3);
    HOST_CHECK(Draw.setup.textures[1].wrap == 3);
    HOST_CHECK(Card.stage[2][0] == 11);
    HOST_CHECK(Card.stage[2][D3DTSS_TEXCOORDINDEX] == 1);
    HOST_CHECK(Card.stage[2][D3DTSS_TEXTURETRANSFORMFLAGS] == 0);
    HOST_CHECK(Card.render[D3DRS_WRAP1] == 3);
    HOST_CHECK(Card.render[D3DRS_WRAP0] == 0);

    Caps.TextureCaps = D3DPTEXTURECAPS_PROJECTED;
    apply();
    HOST_CHECK(Draw.setup.textures[1].projection == XDDM_PROJECTION_EMIT);
    HOST_CHECK(Card.stage[2][D3DTSS_TEXTURETRANSFORMFLAGS] == (WINED3D_TTFF_COUNT3 | WINED3D_TTFF_PROJECTED));

    fake_settings.transformed = 1;
    apply();
    HOST_CHECK(Draw.setup.textures[1].divisor == 2);
}

static void test_guard_band(void)
{
    reset();
    apply();
    HOST_CHECK(Draw.setup.guard_band[0] == 10 && Draw.setup.guard_band[1] == 20);
    HOST_CHECK(Draw.setup.guard_band[2] == 110 && Draw.setup.guard_band[3] == 70);

    Caps.GuardBandLeft = Caps.GuardBandTop = -1024.0f;
    Caps.GuardBandRight = Caps.GuardBandBottom = 1024.0f;
    apply();
    HOST_CHECK(Draw.setup.guard_band[0] == -1024 && Draw.setup.guard_band[3] == 1024);

    reset();
    fake_settings.transformed = 1;
    State.render_states[WINED3D_RS_CLIPPING] = FALSE;
    apply();
    HOST_CHECK(Draw.setup.guard_band[0] == 0 && Draw.setup.guard_band[1] == 0);
    HOST_CHECK(Draw.setup.guard_band[2] == 640 && Draw.setup.guard_band[3] == 480);

    reset();
    State.viewports[0].width = 2000;
    apply();
    HOST_CHECK(Draw.setup.guard_band[2] == 640);
}

static void test_fog(void)
{
    reset();
    apply();
    HOST_CHECK(Draw.setup.fog_function == WINED3D_FFP_PS_FOG_OFF);

    State.render_states[WINED3D_RS_FOGENABLE] = TRUE;
    State.render_states[WINED3D_RS_FOGTABLEMODE] = WINED3D_FOG_EXP2;
    fake_settings.fog_mode = WINED3D_FFP_VS_FOG_DEPTH;
    fake_settings.pixel_fog = 1;
    apply();
    HOST_CHECK(Card.render[D3DRS_FOGENABLE] == TRUE);
    HOST_CHECK(Card.render[D3DRS_FOGTABLEMODE] == WINED3D_FOG_NONE);
    HOST_CHECK(Draw.setup.fog_function == WINED3D_FFP_PS_FOG_EXP2);

    Caps.RasterCaps |= D3DPRASTERCAPS_FOGTABLE;
    apply();
    HOST_CHECK(Card.render[D3DRS_FOGTABLEMODE] == WINED3D_FOG_EXP2);
    HOST_CHECK(Draw.setup.fog_function == WINED3D_FFP_PS_FOG_OFF);

    State.render_states[WINED3D_RS_FOGTABLEMODE] = WINED3D_FOG_NONE;
    State.render_states[WINED3D_RS_FOGVERTEXMODE] = WINED3D_FOG_LINEAR;
    fake_settings.pixel_fog = 0;
    apply();
    HOST_CHECK(Draw.setup.fog_function == WINED3D_FFP_PS_FOG_LINEAR);
    HOST_CHECK(Card.render[D3DRS_FOGVERTEXMODE] == 0);
    HOST_CHECK(Card.render[D3DRS_FOGTABLEMODE] == WINED3D_FOG_NONE);

    fake_settings.vertex_fog = WINED3D_FFP_PS_FOG_EXP;
    apply();
    HOST_CHECK(Draw.setup.fog_function == WINED3D_FFP_PS_FOG_EXP);

    fake_settings.fog_mode = WINED3D_FFP_VS_FOG_FOGCOORD;
    apply();
    HOST_CHECK(Draw.setup.fog_function == WINED3D_FFP_PS_FOG_OFF);
}

static void test_colour_key(void)
{
    reset();
    State.render_states[WINED3D_RS_COLORKEYENABLE] = TRUE;
    apply();
    HOST_CHECK(Card.render[41] == FALSE);
    Draw.textures[0].colour_key = TRUE;
    apply();
    HOST_CHECK(Card.render[41] == TRUE);
}

static void test_hardware_transform(void)
{
    struct wined3d_light_constants *light = &Vs.light.lights[0];

    reset();
    Caps.DevCaps = D3DDEVCAPS_HWTRANSFORMANDLIGHT;
    Caps.VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7
            | D3DVTXPCAPS_DIRECTIONALLIGHTS | D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER;
    fake_settings.lighting = 1;
    fake_settings.spot_light_count = 1;
    fake_settings.directional_light_count = 1;
    State.render_states[WINED3D_RS_AMBIENT] = 0x102030;
    State.texture_states[0][WINED3D_TSS_TEXCOORD_INDEX] = 1 | WINED3DTSS_TCI_CAMERASPACENORMAL;
    State.texture_states[0][WINED3D_TSS_TEXTURE_TRANSFORM_FLAGS] = WINED3D_TTFF_COUNT2;
    State.render_states[WINED3D_RS_WRAP1] = 2;
    Vs.modelview.not_blended.modelview_matrix._41 = 7.0f;
    Vs.projection_matrix._43 = 8.0f;
    Vs.texture_matrices[0]._21 = 9.0f;
    Vs.material.power = 12.0f;
    Vs.material.ambient.r = 0.5f;
    light->diffuse.g = 0.25f;
    light->position.x = 3.0f;
    light->direction.z = 1.0f;
    light->range = 100.0f;
    light->falloff = 1.0f;
    light->cos_half_theta = cosf(0.25f);
    light->cos_half_phi = cosf(0.5f);
    light->quad_att = 2.0f;
    Vs.light.lights[1].direction.y = 1.0f;
    apply();
    HOST_CHECK(Draw.setup.hardware == TRUE);
    HOST_CHECK(Card.render[D3DRS_LIGHTING] == TRUE);
    HOST_CHECK(Card.render[D3DRS_CLIPPING] == TRUE);
    HOST_CHECK(Card.render[D3DRS_AMBIENT] == 0x102030);
    HOST_CHECK(Card.render[D3DRS_WRAP1] == 2);
    HOST_CHECK(Card.stage[0][D3DTSS_TEXCOORDINDEX] == (1 | WINED3DTSS_TCI_CAMERASPACENORMAL));
    HOST_CHECK(Card.stage[0][D3DTSS_TEXTURETRANSFORMFLAGS] == WINED3D_TTFF_COUNT2);
    HOST_CHECK(Card.world[0][12] == 7.0f);
    HOST_CHECK(Card.view[0] == 1.0f && Card.view[12] == 0.0f);
    HOST_CHECK(Card.projection[14] == 8.0f);
    HOST_CHECK(Card.texture[0][4] == 9.0f);
    HOST_CHECK(Card.material[16] == 12.0f && Card.material[4] == 0.5f);
    HOST_CHECK(Card.lights_on == 3);
    HOST_CHECK(Card.light[0].dltType == D3DLIGHT_SPOT);
    HOST_CHECK(Card.light[0].dcvDiffuse.g == 0.25f);
    HOST_CHECK(Card.light[0].dvPosition.x == 3.0f);
    HOST_CHECK(Card.light[0].dvDirection.z == 1.0f);
    HOST_CHECK(fabsf(Card.light[0].dvTheta - 0.5f) < 0.001f);
    HOST_CHECK(fabsf(Card.light[0].dvPhi - 1.0f) < 0.001f);
    HOST_CHECK(Card.light[0].dvAttenuation2 == 2.0f);
    HOST_CHECK(Card.light[1].dltType == D3DLIGHT_DIRECTIONAL);
    HOST_CHECK(Card.light[1].dvDirection.y == -1.0f);

    fake_settings.spot_light_count = 0;
    apply();
    HOST_CHECK(Card.lights_on == 1);

    fake_settings.lighting = 0;
    apply();
    HOST_CHECK(Draw.setup.hardware == TRUE);
}

static void check_software(const char *why)
{
    apply();
    HOST_CHECK_MSG(!Draw.setup.hardware, "%s\n", why);
    HOST_CHECK_MSG(Card.render[D3DRS_LIGHTING] == FALSE, "%s\n", why);
}

static void hardware(void)
{
    reset();
    Caps.DevCaps = D3DDEVCAPS_HWTRANSFORMANDLIGHT;
    Caps.VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7
            | D3DVTXPCAPS_DIRECTIONALLIGHTS | D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER;
    apply();
    HOST_CHECK(Draw.setup.hardware == TRUE);
}

static void test_software_fallback(void)
{
    hardware();
    fake_settings.transformed = 1;
    check_software("transformed");
    hardware();
    State.render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = TRUE;
    check_software("asked for");
    hardware();
    fake_settings.vertexblends = 2;
    check_software("blending");
    Caps.MaxVertexBlendMatrices = 3;
    apply();
    HOST_CHECK(Draw.setup.hardware == TRUE);
    hardware();
    fake_settings.lighting = 1;
    fake_settings.point_light_count = 3;
    Caps.MaxActiveLights = 2;
    check_software("lights");
    hardware();
    fake_settings.lighting = 1;
    fake_settings.point_light_count = 1;
    Caps.VertexProcessingCaps &= ~D3DVTXPCAPS_POSITIONALLIGHTS;
    check_software("positional lights");
    hardware();
    fake_settings.lighting = 1;
    fake_settings.parallel_point_light_count = 1;
    check_software("parallel point lights");
    hardware();
    State.texture_states[0][WINED3D_TSS_TEXCOORD_INDEX] = WINED3DTSS_TCI_CAMERASPACENORMAL;
    Caps.VertexProcessingCaps &= ~D3DVTXPCAPS_TEXGEN;
    check_software("generated coordinates");
    hardware();
    State.texture_states[0][WINED3D_TSS_TEXCOORD_INDEX] = WINED3DTSS_TCI_SPHEREMAP;
    check_software("sphere map");
    hardware();
    State.extra_vs_args.clip_planes = 0x40 >> 1;
    Caps.MaxUserClipPlanes = 2;
    check_software("clip planes");
    hardware();
    fake_settings.per_vertex_point_size = 1;
    fake_settings.point_size = 1;
    check_software("point size");
}

static struct wined3d_vec4 VertexConstants[1];
static struct wined3d_ivec4 VertexIntegers[1];
static BOOL VertexBooleans[1];

static const struct xddm_sample_texture Sample;

static void test_vertex_program(void)
{
    reset();
    hardware();
    Draw.program = Program;
    Draw.vertex_samples = &Sample;
    Draw.float_constants = VertexConstants;
    Draw.integer_constants = VertexIntegers;
    Draw.boolean_constants = VertexBooleans;
    Draw.level = 8;
    fake_settings.fog_mode = WINED3D_FFP_VS_FOG_DEPTH;
    State.texture_states[1][WINED3D_TSS_COLOR_OP] = WINED3D_TOP_ADD;
    State.texture_states[1][WINED3D_TSS_TEXCOORD_INDEX] = WINED3DTSS_TCI_CAMERASPACENORMAL | 5;
    State.texture_states[1][WINED3D_TSS_TEXTURE_TRANSFORM_FLAGS] = WINED3D_TTFF_COUNT3 | WINED3D_TTFF_PROJECTED;
    State.render_states[WINED3D_RS_WRAP1] = 2;
    State.render_states[WINED3D_RS_FOGENABLE] = TRUE;
    Draw.textures[1].id = 12;
    Draw.textures[1].components = 2;
    apply();
    HOST_CHECK(Draw.setup.program == Program && !Draw.setup.hardware && Draw.setup.vertex_textures == &Sample);
    HOST_CHECK(Draw.setup.float_constants == VertexConstants && Draw.setup.integer_constants == VertexIntegers);
    HOST_CHECK(Draw.setup.boolean_constants == VertexBooleans);
    HOST_CHECK(Card.render[D3DRS_LIGHTING] == FALSE && Card.pixel_shader == UNSET);
    HOST_CHECK(Draw.setup.texture_count == 2 && Draw.setup.textures[1].stage == 1 && Draw.setup.textures[1].wrap == 2);
    HOST_CHECK(Draw.setup.textures[1].components == 2 && Draw.setup.textures[1].divisor == 2);
    HOST_CHECK(Draw.setup.shaded_fog && Draw.setup.fog_function == WINED3D_FFP_PS_FOG_OFF);
    HOST_CHECK(Card.render[D3DRS_FOGTABLEMODE] == WINED3D_FOG_NONE);

    State.render_states[WINED3D_RS_FOGTABLEMODE] = WINED3D_FOG_EXP;
    apply();
    HOST_CHECK(!Draw.setup.shaded_fog && Draw.setup.fog_function == WINED3D_FFP_PS_FOG_EXP);
    Caps.RasterCaps |= D3DPRASTERCAPS_FOGTABLE;
    apply();
    HOST_CHECK(!Draw.setup.shaded_fog && Draw.setup.fog_function == WINED3D_FFP_PS_FOG_OFF);
    HOST_CHECK(Card.render[D3DRS_FOGTABLEMODE] == WINED3D_FOG_EXP);
    State.render_states[WINED3D_RS_FOGTABLEMODE] = WINED3D_FOG_NONE;
    State.render_states[WINED3D_RS_FOGENABLE] = FALSE;
    apply();
    HOST_CHECK(!Draw.setup.shaded_fog);
}

static void pixel_program(DWORD handle, DWORD samplers, DWORD coordinates)
{
    memset(&Pixel, 0, sizeof(Pixel));
    Pixel.handle = handle;
    Pixel.samplers = samplers;
    Pixel.coordinates = coordinates;
    Pixel.constant_count = 32;
    Draw.pixel = &Pixel;
    Draw.pixel_constants = PixelConstants;
}

static void test_pixel_program(void)
{
    static struct wined3d_format four, one;
    unsigned int i;

    reset();
    Draw.level = 8;
    Caps.PixelShaderVersion = D3DPS_VERSION(1, 4);
    four.component_count = 4;
    one.component_count = 1;
    Streams.use_map = (1u << WINED3D_FFP_TEXCOORD0) | (1u << (WINED3D_FFP_TEXCOORD0 + 5));
    Streams.elements[WINED3D_FFP_TEXCOORD0].format = &four;
    Streams.elements[WINED3D_FFP_TEXCOORD0 + 5].format = &one;
    for (i = 0; i < ARRAY_SIZE(PixelConstants); ++i)
        PixelConstants[i].x = i + 1;
    State.texture_states[0][WINED3D_TSS_COLOR_OP] = WINED3D_TOP_DISABLE;
    State.texture_states[1][WINED3D_TSS_TEXCOORD_INDEX] = 5;
    State.texture_states[2][WINED3D_TSS_TEXCOORD_INDEX] = WINED3DTSS_TCI_CAMERASPACENORMAL;
    State.texture_states[2][WINED3D_TSS_BUMPENV_MAT01] = 77;
    State.texture_states[3][WINED3D_TSS_TEXTURE_TRANSFORM_FLAGS] = WINED3D_TTFF_COUNT3 | WINED3D_TTFF_PROJECTED;
    fake_settings.texgen[1] = 5;
    fake_settings.texgen[2] = WINED3DTSS_TCI_CAMERASPACENORMAL;
    fake_settings.texgen[3] = 3;
    State.sampler[WINED3D_SHADER_TYPE_PIXEL][9] = &Sampler[0];
    pixel_program(5, (1u << 0) | (1u << 2) | (1u << 9), 0xd);
    Pixel.projects = TRUE;
    Pixel.used[0] = 0x3e;
    Pixel.defined[0] = 0x4;
    Draw.textures[0].id = 21;
    Draw.textures[2].id = 22;
    Draw.textures[9].id = 23;
    apply();
    HOST_CHECK(Card.pixel_shader == 5);
    HOST_CHECK(Card.stage[0][0] == 21 && Card.stage[1][0] == UNSET && Card.stage[2][0] == 22 && Card.stage[9][0] == 23);
    HOST_CHECK(Card.stage[2][D3DTSS_BUMPENVMAT01] == 77);
    HOST_CHECK(Card.stage[9][XDDM_TSS_ADDRESSU] == WINED3D_TADDRESS_WRAP);
    HOST_CHECK(Card.stage[0][D3DTSS_COLOROP] == UNSET);
    HOST_CHECK(Draw.setup.texture_count == 4);
    for (i = 0; i < 4; ++i)
        HOST_CHECK(Draw.setup.textures[i].stage == i && Card.stage[i][D3DTSS_TEXCOORDINDEX] == i);
    HOST_CHECK(Draw.setup.textures[0].components == 4 && Draw.setup.textures[1].components == 1);
    HOST_CHECK(Draw.setup.textures[2].components == 3 && Draw.setup.textures[3].components == 2);
    HOST_CHECK(Draw.setup.textures[0].projection == XDDM_PROJECTION_NONE);
    HOST_CHECK(Draw.setup.textures[3].projection == XDDM_PROJECTION_DIVIDE);
    HOST_CHECK(Card.stage[0][D3DTSS_TEXTURETRANSFORMFLAGS] == 0);
    HOST_CHECK(Card.constants_sent == 4 && Card.pixel_constants[1][0] == 2.0f && Card.pixel_constants[3][0] == 4.0f
            && Card.pixel_constants[5][0] == 6.0f && ((DWORD *)Card.pixel_constants[2])[0] == UNSET);
    apply();
    HOST_CHECK(Card.constants_sent == 4);

    Pixel.projects = FALSE;
    apply();
    HOST_CHECK(Draw.setup.textures[3].projection == XDDM_PROJECTION_NONE && Draw.setup.textures[3].components == 3);
    Pixel.projects = TRUE;

    pixel_program(7, 1, 1);
    Pixel.used[0] = 0x4;
    Pixel.defined[0] = 0x2;
    Card.constants_sent = 0;
    apply();
    HOST_CHECK(Card.pixel_shader == 7 && Card.constants_sent == 1 && Card.pixel_constants[2][0] == 3.0f);
    pixel_program(5, 1, 1);
    Pixel.used[0] = 0xe;
    Pixel.defined[0] = 0x4;
    Card.constants_sent = 0;
    Card.pixel_constants[1][0] = 0.0f;
    apply();
    HOST_CHECK(Card.constants_sent == 1 && Card.pixel_constants[1][0] == 2.0f);

    Draw.program = Program;
    OutputMask[XDDM_OUTPUT_TEXTURE] = 1;
    OutputMask[XDDM_OUTPUT_TEXTURE + 1] = 7;
    OutputMask[XDDM_OUTPUT_TEXTURE + 2] = 15;
    pixel_program(9, 1, 0xf);
    apply();
    HOST_CHECK(Draw.setup.texture_count == 4 && Draw.setup.textures[0].components == 1);
    HOST_CHECK(Draw.setup.textures[1].components == 3 && Draw.setup.textures[2].components == 4);
    HOST_CHECK(Draw.setup.textures[3].components == 2);

    Draw.pixel = NULL;
    apply();
    HOST_CHECK(Card.pixel_shader == 0 && Card.stage[0][D3DTSS_COLOROP] == WINED3D_TOP_DISABLE);
    HOST_CHECK(Draw.setup.texture_count == 0);
}

static void test_pixel_program_with_card_transform(void)
{
    reset();
    hardware();
    Draw.level = 8;
    State.texture_states[1][WINED3D_TSS_TEXCOORD_INDEX] = 3;
    State.texture_states[1][WINED3D_TSS_TEXTURE_TRANSFORM_FLAGS] = WINED3D_TTFF_COUNT2;
    Vs.texture_matrices[1]._11 = 4.0f;
    State.render_states[WINED3D_RS_WRAP3] = 1;
    pixel_program(5, 1, 3);
    apply();
    HOST_CHECK(Card.render[D3DRS_WRAP3] == 1);
    HOST_CHECK(Draw.setup.hardware && Card.stage[1][D3DTSS_TEXCOORDINDEX] == 3);
    HOST_CHECK(Card.stage[1][D3DTSS_TEXTURETRANSFORMFLAGS] == WINED3D_TTFF_COUNT2 && Card.texture[1][0] == 4.0f);
}

static void test_points(void)
{
    reset();
    hardware();
    Draw.level = 8;
    Vs.point.size = 3.0f;
    State.render_states[WINED3D_RS_POINTSIZE] = bits(3.0f);
    State.render_states[WINED3D_RS_POINTSIZE_MIN] = bits(1.0f);
    State.render_states[WINED3D_RS_POINTSIZE_MAX] = bits(32.0f);
    State.render_states[WINED3D_RS_POINTSCALEENABLE] = TRUE;
    State.render_states[WINED3D_RS_POINTSCALE_A] = bits(0.5f);
    Caps.MaxPointSize = 64.0f;
    fake_settings.per_vertex_point_size = 1;
    apply();
    HOST_CHECK(!Draw.setup.hardware && !Draw.setup.point_size && Card.render[D3DRS_POINTSCALEENABLE] == FALSE);
    HOST_CHECK(Card.render[D3DRS_POINTSIZE] == bits(3.0f) && Card.render[D3DRS_POINTSIZE_MAX] == bits(32.0f));
    Caps.FVFCaps = D3DFVFCAPS_PSIZE;
    apply();
    HOST_CHECK(Draw.setup.hardware && Draw.setup.point_size && Card.render[D3DRS_POINTSCALEENABLE] == TRUE);
    HOST_CHECK(Card.render[D3DRS_POINTSIZE_MIN] == bits(1.0f) && Card.render[D3DRS_POINTSCALE_A] == bits(0.5f));
    Draw.level = 7;
    apply();
    HOST_CHECK(!Draw.setup.hardware && !Draw.setup.point_size);
    Draw.level = 8;
    Caps.MaxPointSize = 1.0f;
    apply();
    HOST_CHECK(!Draw.setup.point_size);
}

static WORD Indices[16];

static void level9(void)
{
    reset();
    Draw.level = 9;
    Caps.VertexShaderVersion = D3DVS_VERSION(3, 0);
    Caps.PixelShaderVersion = D3DPS_VERSION(3, 0);
    Caps.NumSimultaneousRTs = 4;
    Caps.PrimitiveMiscCaps = D3DPMISCCAPS_COLORWRITEENABLE;
    xddm_stream_use_buffers(&Stream, Indices, ARRAY_SIZE(Indices), 1);
    xddm_stream_use_declarations(&Stream);
}

static void test_level9_states(void)
{
    static const struct { BYTE from, to; } states[] =
    {
        { WINED3D_RS_ANTIALIASEDLINEENABLE, D3DRS_ANTIALIASEDLINEENABLE },
        { WINED3D_RS_TWOSIDEDSTENCILMODE, D3DRS_TWOSIDEDSTENCILMODE },
        { WINED3D_RS_BACK_STENCILFAIL, D3DRS_CCW_STENCILFAIL },
        { WINED3D_RS_BACK_STENCILZFAIL, D3DRS_CCW_STENCILZFAIL },
        { WINED3D_RS_BACK_STENCILPASS, D3DRS_CCW_STENCILPASS },
        { WINED3D_RS_BACK_STENCILFUNC, D3DRS_CCW_STENCILFUNC },
        { WINED3D_RS_BLENDFACTOR, D3DRS_BLENDFACTOR },
        { WINED3D_RS_SRGBWRITEENABLE, D3DRS_SRGBWRITEENABLE },
        { WINED3D_RS_SEPARATEALPHABLENDENABLE, D3DRS_SEPARATEALPHABLENDENABLE },
        { WINED3D_RS_SRCBLENDALPHA, D3DRS_SRCBLENDALPHA },
        { WINED3D_RS_DESTBLENDALPHA, D3DRS_DESTBLENDALPHA },
        { WINED3D_RS_BLENDOPALPHA, D3DRS_BLENDOPALPHA },
        { WINED3D_RS_COLORWRITEENABLE1, D3DRS_COLORWRITEENABLE1 },
        { WINED3D_RS_COLORWRITEENABLE2, D3DRS_COLORWRITEENABLE2 },
        { WINED3D_RS_COLORWRITEENABLE3, D3DRS_COLORWRITEENABLE3 },
        { WINED3D_RS_SLOPESCALEDEPTHBIAS, D3DRS_SLOPESCALEDEPTHBIAS },
        { WINED3D_RS_DEPTHBIAS, D3DRS_DEPTHBIAS },
        { WINED3D_RS_SCISSORTESTENABLE, D3DRS_SCISSORTESTENABLE },
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(states); ++i)
    {
        level9();
        ((DWORD *)State.render_states)[states[i].from] = 0x40 + i;
        Draw.level = 8;
        Stream.declarations = FALSE;
        apply();
        HOST_CHECK_MSG(Card.render[states[i].to] == UNSET, "state %u on an older driver", states[i].to);
        level9();
        ((DWORD *)State.render_states)[states[i].from] = 0x40 + i;
        apply();
        HOST_CHECK_MSG(Card.render[states[i].to] == 0x40 + i, "state %u: %x", states[i].to, (unsigned)Card.render[states[i].to]);
        HOST_CHECK(Card.render[XDDM_RS_ZBIAS] == UNSET);
    }

    level9();
    Draw.level = 8;
    Stream.declarations = FALSE;
    apply();
    HOST_CHECK(Card.stage[0][D3DTSS_CONSTANT] == UNSET && Card.stage[0][29] == UNSET);

    level9();
    State.scissor_rect_count = 1;
    State.scissor_rects[0] = (RECT){ -5, 6, 700, 60 };
    State.texture_states[0][WINED3D_TSS_CONSTANT] = 0x01020304;
    Sampler[0].desc.srgb_decode = TRUE;
    apply();
    HOST_CHECK(Card.stage[0][D3DTSS_CONSTANT] == 0x01020304 && Card.stage[0][29] == 1);
    HOST_CHECK(Card.scissor.left == (LONG)UNSET);
    ((DWORD *)State.render_states)[WINED3D_RS_SCISSORTESTENABLE] = TRUE;
    apply();
    HOST_CHECK(Card.scissor.left == 0 && Card.scissor.top == 6 && Card.scissor.right == 640 && Card.scissor.bottom == 60);
}

static void test_old_depth_bias(void)
{
    level9();
    State.render_states[WINED3D_RS_DEPTHBIAS] = 16;
    apply();
    HOST_CHECK(Card.render[D3DRS_DEPTHBIAS] == bits(-16.0f / 65536.0f));
}

static void test_targets(void)
{
    level9();
    Draw.extra_targets[0] = 8;
    Draw.extra_targets[2] = 9;
    apply();
    HOST_CHECK(Card.targets[0] == 3 && Card.targets[1] == 8 && Card.targets[2] == 0 && Card.targets[3] == 9 && Card.depth == 4);
    level9();
    Caps.NumSimultaneousRTs = 1;
    apply();
    HOST_CHECK(Card.targets[0] == 3 && Card.targets[1] == UNSET);
}

static struct wined3d_vec4 Floats[256];
static struct wined3d_ivec4 Integers[16];
static BOOL Booleans[16];

static struct wined3d_sampler VertexSampler;

static void test_card_vertex_shader(void)
{
    static struct xddm_vertex_layout Layout;
    unsigned int i;

    level9();
    for (i = 0; i < 256; ++i)
        Floats[i].x = i;
    for (i = 0; i < 16; ++i)
    {
        Integers[i].x = 100 + i;
        Booleans[i] = 200 + i;
    }
    memset(&Vertex, 0, sizeof(Vertex));
    Vertex.handle = 11;
    Vertex.constant_count = 256;
    Vertex.used[0] = 0x6;
    Vertex.used[7] = 0x80000000;
    Vertex.defined[0] = 0x4;
    Vertex.integers = 0x8;
    Vertex.booleans = 0x8001;
    Draw.vertex = &Vertex;
    Draw.layout = &Layout;
    Draw.float_constants = Floats;
    Draw.integer_constants = Integers;
    Draw.boolean_constants = Booleans;
    State.extra_vs_args.clip_planes = 2;
    State.render_states[WINED3D_RS_FOGENABLE] = TRUE;
    State.render_states[WINED3D_RS_POINTSCALEENABLE] = TRUE;
    pixel_program(5, 1, 3);
    Pixel.integers = 0x2;
    Pixel.booleans = 0x4;
    Draw.pixel_integers = Integers;
    Draw.pixel_booleans = Booleans;
    apply();
    HOST_CHECK(Draw.setup.hardware && Draw.setup.layout == &Layout && !Draw.setup.program);
    HOST_CHECK(Card.vertex_shader == 11 && Card.pixel_shader == 5);
    HOST_CHECK(Card.sent_count[0] == 2 && *(float *)Card.sent[0][1] == 1.0f && *(float *)Card.sent[0][255] == 255.0f);
    HOST_CHECK(Card.sent_count[1] == 1 && Card.sent[1][3][0] == 103);
    HOST_CHECK(Card.sent_count[2] == 2 && Card.sent[2][0][0] == 1 && Card.sent[2][15][0] == 1);
    HOST_CHECK(Card.sent_count[3] == 1 && Card.sent[3][1][0] == 101 && Card.sent_count[4] == 1 && Card.sent[4][2][0] == 1);
    HOST_CHECK(Card.render[D3DRS_CLIPPLANEENABLE] == 2 && Card.render[D3DRS_CLIPPING] == TRUE);
    HOST_CHECK(Card.render[D3DRS_LIGHTING] == FALSE && Card.render[D3DRS_VERTEXBLEND] == 0);
    HOST_CHECK(Card.render[D3DRS_FOGVERTEXMODE] == 0 && Card.render[D3DRS_POINTSCALEENABLE] == FALSE);
    HOST_CHECK(*(DWORD *)Card.projection == UNSET);
    Booleans[0] = 1;
    apply();
    HOST_CHECK(Card.sent_count[0] == 2 && Card.sent_count[2] == 2);

    Vertex.samplers = 0xd;
    Draw.vertex_textures[0].id = 31;
    Draw.vertex_textures[0].mipmapped = TRUE;
    Draw.vertex_textures[0].lod = 2;
    Draw.vertex_textures[2].id = 32;
    Draw.vertex_textures[1].id = 77;
    Caps.TextureFilterCaps |= D3DPTFILTERCAPS_MINFANISOTROPIC | D3DPTFILTERCAPS_MAGFANISOTROPIC;
    VertexSampler.desc.address_u = WINED3D_TADDRESS_CLAMP;
    VertexSampler.desc.address_v = WINED3D_TADDRESS_WRAP;
    VertexSampler.desc.address_w = WINED3D_TADDRESS_MIRROR;
    VertexSampler.desc.min_filter = VertexSampler.desc.mag_filter = WINED3D_TEXF_LINEAR;
    VertexSampler.desc.mip_filter = WINED3D_TEXF_POINT;
    VertexSampler.desc.max_anisotropy = 8;
    VertexSampler.desc.lod_bias = 1.0f;
    VertexSampler.desc.srgb_decode = TRUE;
    State.sampler[WINED3D_SHADER_TYPE_VERTEX][0] = State.sampler[WINED3D_SHADER_TYPE_VERTEX][2]
            = State.sampler[WINED3D_SHADER_TYPE_VERTEX][3] = &VertexSampler;
    apply();
    HOST_CHECK(Card.stage[257][0] == 31 && Card.stage[258][0] == UNSET && Card.stage[259][0] == 32 && Card.stage[260][0] == 0);
    HOST_CHECK(Card.stage[257][XDDM_TSS_ADDRESSU] == WINED3D_TADDRESS_CLAMP && Card.stage[257][XDDM_TSS_ADDRESSW] == WINED3D_TADDRESS_MIRROR);
    HOST_CHECK(Card.stage[257][XDDM_TSS_MINFILTER] == 2 && Card.stage[257][XDDM_TSS_MAGFILTER] == 2);
    HOST_CHECK(Card.stage[257][XDDM_TSS_MIPFILTER] == WINED3D_TEXF_POINT && Card.stage[259][XDDM_TSS_MIPFILTER] == WINED3D_TEXF_NONE);
    HOST_CHECK(Card.stage[257][XDDM_TSS_MAXMIPLEVEL] == 2 && Card.stage[257][XDDM_TSS_SRGBTEXTURE] == 1);
    HOST_CHECK(Card.stage[257][XDDM_TSS_MIPMAPLODBIAS] == bits(1.0f) && Card.stage[260][XDDM_TSS_ADDRESSU] == UNSET);
    HOST_CHECK(!Draw.setup.vertex_textures);
    Vertex.samplers = 0;

    Vertex.handle = 13;
    Vertex.defined_integers = 0x8;
    Vertex.defined_booleans = 0x1;
    apply();
    HOST_CHECK(Card.sent_count[1] == 1 && Card.sent_count[2] == 2);
    Vertex.handle = 11;
    Vertex.defined_integers = Vertex.defined_booleans = 0;
    apply();
    HOST_CHECK(Card.sent_count[1] == 2 && Card.sent_count[2] == 3);

    Draw.instance = 3;
    Draw.pixel = NULL;
    State.render_states[WINED3D_RS_FOGTABLEMODE] = WINED3D_FOG_LINEAR;
    State.texture_states[0][WINED3D_TSS_TEXTURE_TRANSFORM_FLAGS] = WINED3D_TTFF_COUNT2;
    apply();
    HOST_CHECK(Draw.setup.instance == 3 && Card.render[D3DRS_FOGVERTEXMODE] == 0);
    HOST_CHECK(*(DWORD *)Card.texture[0] == UNSET && Card.pixel_shader == 0);

    Draw.vertex = NULL;
    Draw.layout = NULL;
    apply();
    HOST_CHECK(Card.vertex_shader == 0 && !Draw.setup.hardware && !Draw.setup.layout);
}

static void check_patch_states(unsigned int level, BOOL sent)
{
    static const DWORD Old[] = {D3DRS_PATCHEDGESTYLE, WINED3D_RS_PATCHSEGMENTS, D3DRS_POSITIONDEGREE, D3DRS_NORMALDEGREE};
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(Old); ++i)
        HOST_CHECK_MSG(Card.render[Old[i]] == (sent ? 0x100 + Old[i] : UNSET), "level %u state %lu\n", level, (long)Old[i]);
    for (i = D3DRS_MINTESSELLATIONLEVEL; i <= D3DRS_ENABLEADAPTIVETESSELLATION; ++i)
        HOST_CHECK_MSG(Card.render[i] == (sent && level >= 9 ? 0x100 + i : UNSET), "level %u state %u\n", level, i);
}

static void test_patch_states(void)
{
    static struct xddm_vertex_layout Layout;
    static const float one = 1.0f;
    unsigned int level, i;

    hardware();
    Draw.level = 7;
    Caps.DevCaps |= D3DDEVCAPS_RTPATCHES | D3DDEVCAPS_NPATCHES;
    State.render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = TRUE;
    apply();
    HOST_CHECK(Card.render[WINED3D_RS_PATCHSEGMENTS] == UNSET);
    for (level = 7; level <= 9; ++level)
    {
        hardware();
        Draw.level = level;
        for (i = WINED3D_RS_PATCHEDGESTYLE; i <= WINED3D_RS_ENABLEADAPTIVETESSELLATION; ++i)
            State.render_states[i] = 0x100 + i;
        apply();
        check_patch_states(level, FALSE);
        Caps.DevCaps |= level & 1 ? D3DDEVCAPS_RTPATCHES : D3DDEVCAPS_NPATCHES;
        apply();
        HOST_CHECK(Draw.setup.hardware);
        check_patch_states(level, level >= 8);
        if (level < 8)
            continue;

        State.render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = TRUE;
        apply();
        HOST_CHECK(!Draw.setup.hardware && !memcmp(&Card.render[WINED3D_RS_PATCHSEGMENTS], &one, sizeof(one)));
        State.render_states[WINED3D_RS_SOFTWAREVERTEXPROCESSING] = FALSE;
        if (level < 9)
            continue;

        level9();
        for (i = WINED3D_RS_PATCHEDGESTYLE; i <= WINED3D_RS_ENABLEADAPTIVETESSELLATION; ++i)
            State.render_states[i] = 0x100 + i;
        Caps.DevCaps |= D3DDEVCAPS_NPATCHES;
        memset(&Vertex, 0, sizeof(Vertex));
        Vertex.handle = 11;
        Draw.vertex = &Vertex;
        Draw.layout = &Layout;
        Draw.float_constants = Floats;
        Draw.integer_constants = Integers;
        Draw.boolean_constants = Booleans;
        apply();
        check_patch_states(level, TRUE);
        Draw.vertex = NULL;
        Draw.layout = NULL;
    }
}

int main(void)
{
    test_patch_states();
    test_level9_states();
    test_old_depth_bias();
    test_targets();
    test_card_vertex_shader();
    test_vertex_program();
    test_pixel_program();
    test_pixel_program_with_card_transform();
    test_points();
    test_basic_states();
    test_no_depth_buffer();
    test_w_buffer();
    test_depth_bias();
    test_colour_mask();
    test_stage_states();
    test_missing_texture();
    test_stage_limit();
    test_coordinates();
    test_guard_band();
    test_fog();
    test_colour_key();
    test_hardware_transform();
    test_software_fallback();
    return HOST_CHECK_DONE();
}
