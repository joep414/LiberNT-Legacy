/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex processing gives the same results with every instruction set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/xddm_simd.c"
#include <math.h>
#include <hostcheck.h>

#define VERTICES 96
#define ROUNDS 2400

static DWORD Features;

BOOL WINAPI IsProcessorFeaturePresent(DWORD Feature) { return Features >> Feature & 1; }

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }

BOOL wined3d_array_reserve(void **ppElements, SIZE_T *pCapacity, SIZE_T Count, SIZE_T Size)
{
    if (Count <= *pCapacity) return TRUE;
    *ppElements = realloc(*ppElements, Count * Size);
    *pCapacity = Count;
    return *ppElements != NULL;
}

static void TestChoice(void)
{
    static const struct { DWORD Features; xddm_vertex_draw_func Draw; } Tests[] =
    {
        { 0, xddm_vertex_draw },
        { 1 << PF_MMX_INSTRUCTIONS_AVAILABLE, xddm_vertex_draw },
        { 1 << PF_3DNOW_INSTRUCTIONS_AVAILABLE, xddm_vertex_draw_3dnow },
        { 1 << PF_XMMI_INSTRUCTIONS_AVAILABLE, xddm_vertex_draw_sse },
        { 1 << PF_XMMI_INSTRUCTIONS_AVAILABLE | 1 << PF_3DNOW_INSTRUCTIONS_AVAILABLE, xddm_vertex_draw_sse },
        { 1 << PF_XMMI_INSTRUCTIONS_AVAILABLE | 1 << PF_XMMI64_INSTRUCTIONS_AVAILABLE, xddm_vertex_draw_sse2 },
        { ~0u, xddm_vertex_draw_sse2 },
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(Tests); i++)
    {
        Features = Tests[i].Features;
        HOST_CHECK_MSG(xddm_vertex_select() == Tests[i].Draw, "%u", i);
    }
}

static DWORD Sent[0x8000];
static unsigned int cSent;

static HRESULT Submit(void *pOwner, const struct xddm_batch *pBatch, DWORD *pdwError)
{
    const unsigned int cbVertices = pBatch->vertex_count * pBatch->stride;

    HOST_CHECK(4 * cSent + pBatch->command_size + cbVertices + 8 <= sizeof(Sent));
    memcpy(&Sent[cSent], pBatch->commands + pBatch->command_offset, pBatch->command_size);
    cSent += (pBatch->command_size + 3) / 4;
    memcpy(&Sent[cSent], pBatch->vertices, cbVertices);
    cSent += cbVertices / 4;
    return S_OK;
}

static BOOL Same(const DWORD *pA, const DWORD *pB, unsigned int Count)
{
    float a, b;
    unsigned int i;

    for (i = 0; i < Count; i++)
    {
        memcpy(&a, &pA[i], 4);
        memcpy(&b, &pB[i], 4);
        if (pA[i] != pB[i] && !(a != a && b != b))
            return FALSE;
    }
    return TRUE;
}

static unsigned int Pick(unsigned int Count) { return rand() / 7 % Count; }
static float Random(float Range) { return Pick(12) ? Range * (2.0f * rand() / RAND_MAX - 1.0f) : (float)((int)Pick(5) - 2); }
static void Fill(void *pData, unsigned int Count, float Range)
{
    float *p = pData;

    while (Count--)
        *p++ = Random(Range);
}

static BYTE Data[XDDM_PROGRAM_INPUTS][VERTICES * 16];
static struct wined3d_stream_info Info;
static struct wined3d_format Formats[XDDM_PROGRAM_INPUTS];
static struct wined3d_ffp_vs_settings Settings;
static struct wined3d_ffp_vs_constants Constants;
static struct wined3d_ffp_fog_constants Fog;
static struct wined3d_vec4 Floats[XDDM_PROGRAM_CONSTANTS];
static struct wined3d_ivec4 Integers[WINED3D_MAX_CONSTS_I];
static BOOL Booleans[WINED3D_MAX_CONSTS_B];
static struct xddm_sample_texture Textures[XDDM_SAMPLERS];
static struct wined3d_format TextureFormats[2];
static BYTE Texels[2][16 * 16 * 16];
static struct xddm_vertex_setup Setup;

static void Attribute(unsigned int Index, BOOL bFloat)
{
    static const struct { enum wined3d_format_id Id; unsigned int Components; BOOL Float; } Types[] =
    {
        { WINED3DFMT_R32_FLOAT, 1, TRUE }, { WINED3DFMT_R32G32_FLOAT, 2, TRUE }, { WINED3DFMT_R32G32B32_FLOAT, 3, TRUE },
        { WINED3DFMT_R32G32B32A32_FLOAT, 4, TRUE }, { WINED3DFMT_B8G8R8A8_UNORM, 4 }, { WINED3DFMT_R8G8B8A8_UNORM, 4 },
        { WINED3DFMT_R8G8B8A8_UINT, 4 }, { WINED3DFMT_R16G16_SINT, 2 }, { WINED3DFMT_R16G16B16A16_SINT, 4 },
        { WINED3DFMT_R16G16_SNORM, 2 }, { WINED3DFMT_R16G16B16A16_SNORM, 4 }, { WINED3DFMT_R16G16_UNORM, 2 },
        { WINED3DFMT_R16G16B16A16_UNORM, 4 }, { WINED3DFMT_R16G16_FLOAT, 2 }, { WINED3DFMT_R16G16B16A16_FLOAT, 4 },
    };
    unsigned int Type = Pick(bFloat ? 4 : ARRAY_SIZE(Types)), i;

    Formats[Index].id = Types[Type].Id;
    Formats[Index].component_count = Types[Type].Components;
    Info.elements[Index].format = &Formats[Index];
    Info.elements[Index].data.addr = Data[Index];
    Info.elements[Index].stride = 16;
    Info.use_map |= 1u << Index;
    if (Types[Type].Float)
        Fill(Data[Index], 4 * VERTICES, 3.0f);
    else
        for (i = 0; i < sizeof(Data[Index]); i++)
            Data[Index][i] = Pick(9) ? rand() >> 5 : 0xff * Pick(2);
}

static void MakeScene(void)
{
    unsigned int i;

    memset(&Info, 0, sizeof(Info));
    memset(&Settings, 0, sizeof(Settings));
    memset(&Constants, 0, sizeof(Constants));
    memset(&Setup, 0, sizeof(Setup));
    Fill(&Constants.modelview, sizeof(Constants.modelview) / 4, 1.5f);
    Fill(&Constants.projection_matrix, 16, 0.2f);
    Constants.projection_matrix._44 += 3.0f;
    Constants.projection_matrix._11 += 0.5f;
    Constants.projection_matrix._22 += 0.5f;
    Constants.projection_matrix._33 += 0.5f;
    Fill(Constants.texture_matrices, sizeof(Constants.texture_matrices) / 4, 1.5f);
    Fill(Constants.clip_planes, sizeof(Constants.clip_planes) / 4, 1.5f);
    Fill(&Constants.material, sizeof(Constants.material) / 4, 1.0f);
    Fill(&Constants.light, sizeof(Constants.light) / 4, 2.0f);
    Fill(&Fog, sizeof(Fog) / 4, 1.0f);
    Constants.point.size = 4.0f;
    Constants.point.scale_const = Constants.point.scale_linear = 0.5f;
    Constants.point_clamp.max = 64.0f;
    Setup.settings = &Settings;
    Setup.constants = &Constants;
    Setup.fog = &Fog;
    Setup.stream_info = &Info;
    Setup.fog_function = Pick(4);
    Setup.viewport.x = 5.0f;
    Setup.viewport.width = 300.0f;
    Setup.viewport.height = 200.0f;
    Setup.viewport.max_z = 1.0f;
    Setup.guard_band[0] = Setup.guard_band[1] = -400.0f;
    Setup.guard_band[2] = Setup.guard_band[3] = 700.0f;
    Setup.clip_planes = Pick(3) ? 0 : Pick(64);
    Setup.legacy_lighting = Pick(2);
    Setup.flat = Pick(2);
    Setup.point_size = Pick(2);
    Setup.shaded_fog = Pick(2);
    Setup.texture_count = Pick(5);
    for (i = 0; i < Setup.texture_count; i++)
    {
        Setup.textures[i].stage = i;
        Setup.textures[i].components = 1 + Pick(3);
        Setup.textures[i].divisor = 3;
        Setup.textures[i].projection = Pick(3);
    }
}

static void MakeFixed(void)
{
    static const unsigned int Generators[] = { WINED3DTSS_TCI_PASSTHRU, WINED3DTSS_TCI_PASSTHRU,
        WINED3DTSS_TCI_CAMERASPACENORMAL, WINED3DTSS_TCI_CAMERASPACEPOSITION, WINED3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR,
        WINED3DTSS_TCI_SPHEREMAP };
    unsigned int i;

    MakeScene();
    for (i = 0; i < WINED3D_FFP_ATTRIBS_COUNT; i++)
        if (i == WINED3D_FFP_POSITION || Pick(4))
            Attribute(i, i == WINED3D_FFP_POSITION);
    Settings.transformed = !Pick(5);
    Settings.vertexblends = Pick(3) ? 0 : Pick(4);
    Settings.normal = Pick(3);
    Settings.normalize = Pick(2);
    Settings.lighting = Pick(3);
    Settings.localviewer = Pick(2);
    Settings.specular_enable = Pick(2);
    Settings.point_light_count = Pick(3);
    Settings.spot_light_count = Pick(3);
    Settings.directional_light_count = Pick(3);
    Settings.diffuse_source = Pick(3);
    Settings.ambient_source = Pick(3);
    Settings.specular_source = Pick(3);
    Settings.fog_mode = Pick(4);
    Settings.ortho_fog = Pick(2);
    for (i = 0; i < WINED3D_MAX_FFP_TEXTURES; i++)
        Settings.texgen[i] = Generators[Pick(ARRAY_SIZE(Generators))] | Pick(8);
}

static DWORD Code[256];

static DWORD Source(void)
{
    static const DWORD Registers[] = { 0x80000000, 0x90000000, 0xa0000000 }, Modifiers[] = { 0, 0, 0, 1, 11, 12 };

    return Registers[Pick(3)] | Pick(8) | (Pick(2) ? 0xe4 : Pick(256)) << 16 | Modifiers[Pick(6)] << 24;
}

static DWORD Target(DWORD dwRegister)
{
    return dwRegister | (Pick(2) ? 15 : 1 + Pick(15)) << 16 | (Pick(4) ? 0 : 1 << 20);
}

static struct xddm_program *MakeProgram(void)
{
    static const struct { BYTE Opcode, Sources; } Operations[] =
    {
        { D3DSIO_MOV, 1 }, { D3DSIO_ADD, 2 }, { D3DSIO_SUB, 2 }, { D3DSIO_MAD, 3 }, { D3DSIO_MAD, 3 }, { D3DSIO_MUL, 2 },
        { D3DSIO_DP3, 2 }, { D3DSIO_DP4, 2 }, { D3DSIO_MIN, 2 }, { D3DSIO_MAX, 2 }, { D3DSIO_SLT, 2 }, { D3DSIO_SGE, 2 },
        { D3DSIO_LRP, 3 }, { D3DSIO_FRC, 1 }, { D3DSIO_ABS, 1 }, { D3DSIO_NRM, 1 }, { D3DSIO_RCP, 1 }, { D3DSIO_RSQ, 1 },
        { D3DSIO_CRS, 2 }, { D3DSIO_M4x4, 2 }, { D3DSIO_M3x3, 2 }, { D3DSIO_TEXLDL, 2 }, { D3DSIO_DST, 2 }, { D3DSIO_LIT, 1 },
    };
    unsigned int c = 0, i, k, Operation;
    DWORD dwTarget;

    Code[c++] = 0xfffe0300;
    for (i = 0; i < 8; i++)
    {
        Code[c++] = 0x0200001f; Code[c++] = 0x80000005 | i << 16; Code[c++] = 0x900f0000 | i;
    }
    for (i = 0; i < 6; i++)
    {
        static const DWORD Usages[] = { 0x80000000, 0x8000000a, 0x8001000a, 0x80000005, 0x80010005, 0x80020005 };
        Code[c++] = 0x0200001f; Code[c++] = Usages[i]; Code[c++] = 0xe00f0000 | i;
    }
    Code[c++] = 0x0200001f; Code[c++] = 0x90000000; Code[c++] = 0xa00f0800;
    for (i = 0; i < 24; i++)
    {
        Operation = Pick(ARRAY_SIZE(Operations));
        dwTarget = Target(i >= 18 ? 0xe0000000 | (i - 18) : 0x80000000 | Pick(8));
        if (Operations[Operation].Opcode == D3DSIO_M4x4 || Operations[Operation].Opcode == D3DSIO_M3x3)
            dwTarget = (dwTarget & 0xf000ffff) | (Operations[Operation].Opcode == D3DSIO_M4x4 ? 15 : 7) << 16;
        if (i == 18)
        {
            Code[c++] = 0x02000001; Code[c++] = 0xe01f0000; Code[c++] = Source();
            continue;
        }
        Code[c++] = Operations[Operation].Opcode | (1 + Operations[Operation].Sources) << 24;
        Code[c++] = dwTarget;
        for (k = 0; k < Operations[Operation].Sources; k++)
        {
            if (k == 1 && Operations[Operation].Opcode == D3DSIO_TEXLDL)
                Code[c++] = 0xa0e40800;
            else if (k == 1 && dwTarget != Code[c - 2])
                Code[c++] = Source();
            else
                Code[c++] = k && (Operations[Operation].Opcode == D3DSIO_M4x4 || Operations[Operation].Opcode == D3DSIO_M3x3)
                        ? 0xa0e40000 | Pick(8) : Source();
        }
    }
    Code[c++] = 0xffff;
    HOST_CHECK(c <= ARRAY_SIZE(Code));
    return xddm_program_create(&sm1_shader_frontend, Code, c * sizeof(DWORD));
}

static void MakeShaded(void)
{
    unsigned int i, k, Level;

    MakeScene();
    for (i = 0; i < 8; i++)
        Attribute(i, FALSE);
    Fill(Floats, sizeof(Floats) / 4, 2.0f);
    Setup.program = MakeProgram();
    HOST_CHECK(Setup.program != NULL);
    Setup.float_constants = Floats;
    Setup.integer_constants = Integers;
    Setup.boolean_constants = Booleans;
    Setup.vertex_textures = Textures;
    memset(Textures, 0, sizeof(Textures));
    k = Pick(2);
    TextureFormats[0].id = WINED3DFMT_R32G32B32A32_FLOAT;
    TextureFormats[0].byte_count = 16;
    TextureFormats[1].id = WINED3DFMT_B8G8R8A8_UNORM;
    TextureFormats[1].byte_count = 4;
    TextureFormats[1].red_size = TextureFormats[1].green_size = TextureFormats[1].blue_size = TextureFormats[1].alpha_size = 8;
    TextureFormats[1].red_offset = 16; TextureFormats[1].green_offset = 8; TextureFormats[1].alpha_offset = 24;
    Fill(Texels[0], sizeof(Texels[0]) / 4, 2.0f);
    for (i = 0; i < sizeof(Texels[1]); i++)
        Texels[1][i] = rand() >> 6;
    Textures[0].format = &TextureFormats[k];
    Textures[0].face_count = 1;
    Textures[0].level_count = 3;
    Textures[0].desc.address_u = 1 + Pick(5);
    Textures[0].desc.address_v = 1 + Pick(5);
    Textures[0].desc.address_w = 1;
    Textures[0].desc.min_filter = Textures[0].desc.mag_filter = 1 + Pick(2);
    Textures[0].desc.mip_filter = Pick(3);
    for (Level = 0; Level < 3; Level++)
    {
        struct xddm_mipmap_level *p = &Textures[0].levels[0][Level];
        p->data = Texels[k];
        p->width = p->height = 16 >> Level;
        p->depth = 1;
        p->row_pitch = p->width * TextureFormats[k].byte_count;
        p->slice_pitch = p->row_pitch * p->height;
    }
}

static unsigned int Run(xddm_vertex_draw_func Draw, enum xddm_primitive Primitive, DWORD *pOut)
{
    static BYTE Commands[0x4000], Vertices[0x10000];
    static struct xddm_stream Stream;
    static struct xddm_vertex_pipe Pipe;

    cSent = 0;
    memset(Sent, 0, sizeof(Sent));
    xddm_stream_init(&Stream, Commands, sizeof(Commands), Vertices, sizeof(Vertices), Submit, NULL);
    HOST_CHECK(Draw(&Pipe, &Setup, &Stream, Primitive, 0, VERTICES, NULL, 0, 0) == S_OK);
    HOST_CHECK(xddm_stream_flush(&Stream) == S_OK);
    memcpy(pOut, Sent, 4 * cSent);
    return cSent;
}

static void TestSame(BOOL bShaded)
{
    static const xddm_vertex_draw_func Draws[] = { xddm_vertex_draw_sse, xddm_vertex_draw_sse2 };
    static const enum xddm_primitive Primitives[] = { XDDM_TRIANGLE_LIST, XDDM_POINT_LIST, XDDM_LINE_LIST };
    static DWORD Expected[ARRAY_SIZE(Sent)], Got[ARRAY_SIZE(Sent)];
    unsigned int i, k, cExpected, cGot, cDrawn = 0;
    enum xddm_primitive Primitive;

    for (i = 0; i < ROUNDS / (bShaded ? 2 : 1); i++)
    {
        srand(i);
        if (bShaded)
            MakeShaded();
        else
            MakeFixed();
        if (bShaded && !Setup.program)
            return;
        Primitive = Primitives[i % ARRAY_SIZE(Primitives)];
        cExpected = Run(xddm_vertex_draw, Primitive, Expected);
        cDrawn += cExpected != 0;
        for (k = 0; k < ARRAY_SIZE(Draws); k++)
        {
            cGot = Run(Draws[k], Primitive, Got);
            HOST_CHECK_MSG(cGot == cExpected && Same(Expected, Got, cGot), "%s %u, version %u", bShaded ? "shaded" : "fixed", i, k);
        }
        if (bShaded)
            xddm_program_destroy((struct xddm_program *)Setup.program);
    }
    HOST_CHECK_MSG(cDrawn > i / 4, "only %u of %u drawn", cDrawn, i);
}

int main(void)
{
    TestChoice();
    TestSame(FALSE);
    TestSame(TRUE);
    return HOST_CHECK_DONE();
}
