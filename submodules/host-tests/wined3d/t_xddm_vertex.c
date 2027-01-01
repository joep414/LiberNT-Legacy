/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertices wined3d transforms, lights and clips for an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/xddm_vertex.c"
#include <hostcheck.h>

#define OP_POINTS 1
#define OP_LINELIST 15
#define OP_TRIANGLELIST 18
#define OP_TRIANGLESTRIP 19
#define OP_INDEXEDTRIANGLESTRIP 20
#define OP_TRIANGLEFAN 21
#define OP_INDEXEDTRIANGLEFAN 22
#define OP_INDEXEDTRIANGLELIST2 26
#define OP_INDEXEDLINELIST2 27

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }

BOOL wined3d_array_reserve(void **ppElements, SIZE_T *pCapacity, SIZE_T Count, SIZE_T Size)
{
    if (Count <= *pCapacity) return TRUE;
    *ppElements = realloc(*ppElements, Count * Size);
    *pCapacity = Count;
    return *ppElements != NULL;
}

struct Input { float Position[4], Normal[3]; DWORD Diffuse, Specular; float Texture[4]; float Weights[3]; };

static BYTE Commands[0x4000], Vertices[0x8000];
static struct xddm_stream Stream;
static struct xddm_vertex_pipe Pipe;
static struct wined3d_ffp_vs_settings Settings;
static struct wined3d_ffp_vs_constants Constants;
static struct wined3d_ffp_fog_constants Fog;
static struct wined3d_stream_info Info;
static struct xddm_vertex_setup Setup;
static struct Input Input[70000];

static WORD Indices[96];
static BYTE Corner[200000][64];
static unsigned int cCorners, cPerPrimitive, cSubmits, cOps, cMostVertices;
static BYTE LastOp;
static DWORD LastFvf, LastStride;

static void AddCorner(const struct xddm_batch *pBatch, unsigned int iVertex)
{
    HOST_CHECK_MSG(iVertex < pBatch->vertex_count, "vertex %u of %u", iVertex, (unsigned)pBatch->vertex_count);
    if (cCorners < ARRAY_SIZE(Corner))
        memcpy(Corner[cCorners++], pBatch->vertices + iVertex * pBatch->stride, min(pBatch->stride, 64));
}

static HRESULT SubmitBuffers(void *pOwner, const struct xddm_batch *pBatch, DWORD *pdwError)
{
    static const BYTE Sizes[] = {4, 0, 0, 8, 8, 12, 24};
    const BYTE *p = pBatch->commands + pBatch->command_offset, *pEnd = p + pBatch->command_size;
    unsigned int i, k;

    cSubmits++;
    LastFvf = pBatch->fvf;
    LastStride = pBatch->stride;
    for (; p < pEnd; p += 4 + Sizes[p[0] - 47])
    {
        const DWORD *pdw = (const DWORD *)(p + 4);

        HOST_CHECK(p[0] >= 47 && p[0] <= 53 && *(const WORD *)(p + 2) == 1);
        if (p[0] < 52)
            continue;
        cOps++;
        LastOp = p[0];
        cPerPrimitive = 3;
        HOST_CHECK(pdw[0] == XDDM_TRIANGLE_LIST);
        for (i = 0; i < pdw[p[0] == 52 ? 2 : 5]; i++)
            for (k = 0; k < 3; k++)
                AddCorner(pBatch, pdw[1] + (p[0] == 52 ? i * 3 + k : Indices[pdw[4] + i * 3 + k]));
    }
    HOST_CHECK(p == pEnd);
    return S_OK;
}

static HRESULT Submit(void *pOwner, const struct xddm_batch *pBatch, DWORD *pdwError)
{
    const BYTE *p = pBatch->commands + pBatch->command_offset, *pEnd = p + pBatch->command_size;

    cSubmits++;
    cMostVertices = max(cMostVertices, pBatch->vertex_count);
    LastFvf = pBatch->fvf;
    LastStride = pBatch->stride;
    while (p < pEnd)
    {
        BYTE bOp = p[0];
        WORD wCount = *(const WORD *)(p + 2), wStart = *(const WORD *)(p + 4);
        const WORD *pw = (const WORD *)(p + 6);
        unsigned int i, k, cIndices = 0, cOut, Index[3];

        cOps++;
        LastOp = bOp;
        cPerPrimitive = bOp == 1 ? 1 : bOp == OP_LINELIST || bOp == OP_INDEXEDLINELIST2 ? 2 : 3;
        cOut = wCount;
        if (bOp == OP_POINTS)
        {
            HOST_CHECK(wCount == 1);
            cOut = wStart;
            wStart = pw[0];
            pw++;
        }
        for (i = 0; i < cOut; i++)
        {
            for (k = 0; k < cPerPrimitive; k++)
            {
                switch (bOp)
                {
                    case OP_INDEXEDLINELIST2: case OP_INDEXEDTRIANGLELIST2: Index[k] = pw[cIndices++]; break;
                    case OP_POINTS: case OP_LINELIST: case OP_TRIANGLELIST: Index[k] = i * cPerPrimitive + k; break;
                    case OP_TRIANGLESTRIP: Index[k] = i + (k ? (i & 1 ? 3 - k : k) : 0); break;
                    case OP_INDEXEDTRIANGLESTRIP: Index[k] = pw[i + (k ? (i & 1 ? 3 - k : k) : 0)]; break;
                    case OP_INDEXEDTRIANGLEFAN: Index[k] = pw[k == 2 ? 0 : i + 1 + k]; break;
                    case OP_TRIANGLEFAN: Index[k] = k == 2 ? 0 : i + 1 + k; break;
                    default: HOST_CHECK_MSG(FALSE, "command %u", bOp); return E_FAIL;
                }
                AddCorner(pBatch, wStart + Index[k]);
            }
        }
        if (bOp == OP_INDEXEDTRIANGLESTRIP || bOp == OP_INDEXEDTRIANGLEFAN)
            cIndices = cOut + 2;
        p = (const BYTE *)(pw + cIndices);
    }
    HOST_CHECK(p == pEnd);
    return S_OK;
}

static const float *Out(unsigned int i) { return (const float *)Corner[i]; }
static DWORD OutDword(unsigned int i, unsigned int j) { return ((const DWORD *)Corner[i])[j]; }

static void Element(unsigned int Index, struct wined3d_format *pFormat, enum wined3d_format_id Id, unsigned int cComponents, void *pData)
{
    pFormat->id = Id;
    pFormat->component_count = cComponents;
    Info.elements[Index].format = pFormat;
    Info.elements[Index].data.addr = pData;
    Info.elements[Index].stride = sizeof(struct Input);
    Info.use_map |= 1u << Index;
}

static void Identity(struct wined3d_matrix *p)
{
    memset(p, 0, sizeof(*p));
    p->_11 = p->_22 = p->_33 = p->_44 = 1.0f;
}

static void Reset(void)
{
    static struct wined3d_format Float2, Float3, Float4, Colour;
    unsigned int i;

    xddm_stream_init(&Stream, Commands, sizeof(Commands), Vertices, sizeof(Vertices), Submit, NULL);
    memset(&Settings, 0, sizeof(Settings));
    memset(&Constants, 0, sizeof(Constants));
    memset(&Fog, 0, sizeof(Fog));
    memset(&Info, 0, sizeof(Info));
    memset(&Setup, 0, sizeof(Setup));
    memset(Input, 0, 1024 * sizeof(*Input));
    Element(WINED3D_FFP_POSITION, &Float3, WINED3DFMT_R32G32B32_FLOAT, 3, Input[0].Position);
    Element(WINED3D_FFP_DIFFUSE, &Colour, WINED3DFMT_B8G8R8A8_UNORM, 4, &Input[0].Diffuse);
    Element(WINED3D_FFP_SPECULAR, &Colour, WINED3DFMT_B8G8R8A8_UNORM, 4, &Input[0].Specular);
    Element(WINED3D_FFP_TEXCOORD0, &Float2, WINED3DFMT_R32G32_FLOAT, 2, Input[0].Texture);
    Float4.id = WINED3DFMT_R32G32B32A32_FLOAT;
    Settings.diffuse = 1;
    Settings.texcoords = 1;
    Identity(&Constants.modelview.not_blended.modelview_matrix);
    Identity(&Constants.modelview.not_blended.normal_matrix);
    Identity(&Constants.projection_matrix);
    for (i = 0; i < ARRAY_SIZE(Constants.texture_matrices); i++)
        Identity(&Constants.texture_matrices[i]);
    Setup.settings = &Settings;
    Setup.constants = &Constants;
    Setup.fog = &Fog;
    Setup.stream_info = &Info;
    Setup.viewport.x = 10.0f;
    Setup.viewport.y = 20.0f;
    Setup.viewport.width = 200.0f;
    Setup.viewport.height = 100.0f;
    Setup.viewport.max_z = 1.0f;
    Setup.guard_band[0] = 10.0f;
    Setup.guard_band[1] = 20.0f;
    Setup.guard_band[2] = 210.0f;
    Setup.guard_band[3] = 120.0f;
    Setup.texture_count = 1;
    Setup.textures[0].components = 2;
    Setup.textures[0].divisor = 3;
    cCorners = cSubmits = cOps = 0;
}

static void PositionFormat(enum wined3d_format_id Id, unsigned int cComponents)
{
    static struct wined3d_format Format;
    Element(WINED3D_FFP_POSITION, &Format, Id, cComponents, Input[0].Position);
}

static void Position(unsigned int i, float x, float y, float z, float w)
{
    Input[i].Position[0] = x; Input[i].Position[1] = y; Input[i].Position[2] = z; Input[i].Position[3] = w;
}

static void Draw(enum xddm_primitive Primitive, unsigned int Start, unsigned int cVertices, const void *pIndices, unsigned int cbIndex, int Base)
{
    cCorners = cOps = 0;
    HOST_CHECK(xddm_vertex_draw(&Pipe, &Setup, &Stream, Primitive, Start, cVertices, pIndices, cbIndex, Base) == S_OK);
    HOST_CHECK(xddm_stream_flush(&Stream) == S_OK);
}

static BOOL Near(double a, double b, double Tolerance) { return fabs(a - b) <= Tolerance; }

static void TestTransform(void)
{
    const float *v;

    Reset();
    Position(0, -0.5f, 0.5f, 0.25f, 0);
    Position(1, 0.5f, 0.5f, 0.5f, 0);
    Position(2, 0.0f, -0.5f, 0.75f, 0);
    Input[1].Diffuse = 0x80402010;
    Input[1].Specular = 0x11223344;
    Input[1].Texture[0] = 3.0f;
    Input[1].Texture[1] = -4.0f;
    Setup.viewport.min_z = 0.5f;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(cCorners == 3 && LastOp == OP_TRIANGLELIST && LastStride == 32 && LastFvf == 0x1c4);
    v = Out(0);
    HOST_CHECK(v[0] == 60.0f && v[1] == 45.0f && v[2] == 0.625f && v[3] == 1.0f);
    HOST_CHECK(OutDword(1, 4) == 0x80402010 && OutDword(1, 5) == 0x11223344 && Out(1)[6] == 3.0f && Out(1)[7] == -4.0f);

    Settings.diffuse = 0;
    Info.use_map &= ~((1u << WINED3D_FFP_DIFFUSE) | (1u << WINED3D_FFP_SPECULAR));
    Constants.projection_matrix._44 = 2.0f;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(Out(0)[3] == 0.5f && Out(0)[0] == 85.0f);
    HOST_CHECK(OutDword(1, 4) == 0xffffffff && !(OutDword(1, 5) & 0xffffff));

    Reset();
    Settings.vertexblends = 1;
    Constants.modelview.modelview_matrices[1] = Constants.modelview.modelview_matrices[0];
    Constants.modelview.modelview_matrices[1]._41 = 0.5f;
    {
        static struct wined3d_format Weight;
        Element(WINED3D_FFP_BLENDWEIGHT, &Weight, WINED3DFMT_R32_FLOAT, 1, Input[0].Weights);
    }
    Input[0].Weights[0] = 0.25f;
    Input[1].Weights[0] = Input[2].Weights[0] = 1.0f;
    Position(1, 0.5f, 0.5f, 0.0f, 0);
    Position(2, 0.0f, -0.5f, 0.0f, 0);
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK_MSG(Near(Out(0)[0], 110.0 + 37.5, 1e-3) && Near(Out(1)[0], 160.0, 1e-3), "%f %f", Out(0)[0], Out(1)[0]);
}

static void TestAssembly(void)
{
    static const WORD Strip[] = {100, 101, 102, 103, 104};
    static const DWORD Sparse[] = {60000, 7, 30000, 7, 30000, 60000};
    static DWORD Many[60000];
    unsigned int i, k, Bad;

    Reset();
    memset(Input, 0, sizeof(Input));
    for (i = 0; i < ARRAY_SIZE(Input); i++)
    {
        Position(i, (i % 7) / 10.0f, (i % 5) / 10.0f, 0.5f, 0);
        Input[i].Texture[0] = i;
    }
    Draw(XDDM_TRIANGLE_LIST, 1, 3, Strip, 2, -90);
    HOST_CHECK(cCorners == 3 && Out(0)[6] == 11.0f && Out(2)[6] == 13.0f);

    Reset();
    for (i = 0; i < 1024; i++)
    {
        Position(i, (i % 7) / 10.0f, (i % 5) / 10.0f, 0.5f, 0);
        Input[i].Texture[0] = i;
    }
    Draw(XDDM_TRIANGLE_STRIP, 3, 5, NULL, 0, 0);
    HOST_CHECK(cCorners == 9 && LastOp == OP_TRIANGLESTRIP && cOps == 1);
    HOST_CHECK(Out(3)[6] == 4.0f && Out(4)[6] == 6.0f && Out(5)[6] == 5.0f);
    Draw(XDDM_TRIANGLE_FAN, 3, 5, NULL, 0, 0);
    HOST_CHECK(cCorners == 9 && LastOp == OP_TRIANGLEFAN && Out(5)[6] == 3.0f);
    Draw(XDDM_POINT_LIST, 3, 5, NULL, 0, 0);
    HOST_CHECK(cCorners == 5 && Out(4)[6] == 7.0f);
    Draw(XDDM_TRIANGLE_LIST, 0, 2, NULL, 0, 0);
    HOST_CHECK(!cCorners);
    Draw(XDDM_TRIANGLE_LIST, 0, 6, Sparse, 4, 0);
    HOST_CHECK(cCorners == 6 && Out(0)[6] == 60000.0f && Out(1)[6] == 7.0f && Out(5)[6] == 60000.0f);

    for (i = 0; i < ARRAY_SIZE(Many); i++)
        Many[i] = (i * 7919u) % 69000;
    Draw(XDDM_TRIANGLE_LIST, 0, ARRAY_SIZE(Many), Many, 4, 100);
    for (i = Bad = 0; i < cCorners; i++)
        Bad += Out(i)[6] != Many[i] + 100;
    HOST_CHECK_MSG(cCorners == ARRAY_SIZE(Many) && !Bad, "%u corners, %u wrong", cCorners, Bad);

    Draw(XDDM_TRIANGLE_STRIP, 0, 30001, NULL, 0, 0);
    for (i = Bad = 0; i < cCorners / 3; i++)
        for (k = 0; k < 3; k++)
            Bad += Out(3 * i + k)[6] != i + (k ? (i & 1 ? 3 - k : k) : 0);
    HOST_CHECK_MSG(cCorners == 3 * 29999 && !Bad, "strip: %u corners, %u wrong", cCorners, Bad);
    Draw(XDDM_TRIANGLE_FAN, 0, 30001, NULL, 0, 0);
    for (i = Bad = 0; i < cCorners / 3; i++)
        for (k = 0; k < 3; k++)
            Bad += Out(3 * i + k)[6] != (k == 2 ? 0 : i + 1 + k);
    HOST_CHECK_MSG(cCorners == 3 * 29999 && !Bad, "fan: %u corners, %u wrong", cCorners, Bad);
}

static void TestIndexBuffer(void)
{
    WORD Source[600];
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(Source); i++)
        Source[i] = (i * 7) % 50;
    Reset();
    Stream.submit = SubmitBuffers;
    xddm_stream_use_buffers(&Stream, Indices, ARRAY_SIZE(Indices), 9);
    for (i = 0; i < 50; i++)
        Position(i, i * 0.01f, i * 0.02f - 0.5f, 0.5f, 1.0f);
    Draw(XDDM_TRIANGLE_LIST, 0, ARRAY_SIZE(Source), Source, sizeof(WORD), 0);
    HOST_CHECK_MSG(cCorners == ARRAY_SIZE(Source) && cSubmits > 1, "%u corners", cCorners);
    for (i = 0; i < cCorners; i++)
        HOST_CHECK(Near((Out(i)[0] - Setup.viewport.x) / Setup.viewport.width, 0.5 + Source[i] * 0.005, 1e-3));
}

static double Random(double Low, double High) { return Low + (High - Low) * rand() / RAND_MAX; }

static double Det(const double a[3], const double b[3], const double c[3])
{
    return a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0]);
}

/* 1 inside, 0 outside, -1 too close to an edge to say */
static int Covered(double c[3][4], double x, double y, const struct wined3d_vec4 *pPlane)
{
    double m[3][3], p[3] = {x, y, 1.0}, d, b[3], z = 0, w = 0, s = 0, Low;
    unsigned int i;

    for (i = 0; i < 3; i++) { m[i][0] = c[i][0]; m[i][1] = c[i][1]; m[i][2] = c[i][3]; }
    d = Det(m[0], m[1], m[2]);
    if (fabs(d) < 1e-3) return -1;
    b[0] = Det(p, m[1], m[2]) / d; b[1] = Det(m[0], p, m[2]) / d; b[2] = Det(m[0], m[1], p) / d;
    Low = min(b[0], min(b[1], b[2]));
    for (i = 0; i < 3; i++) { z += b[i] * c[i][2]; w += b[i] * c[i][3]; }
    for (i = 0; i < 3; i++) s += pPlane ? b[i] * (pPlane->x * c[i][0] + pPlane->y * c[i][1] + pPlane->z * (c[i][3]) + pPlane->w) : 1;
    Low = min(Low, min(z, w - z));
    if (pPlane) Low = min(Low, s);
    return fabs(Low) < 2e-2 ? -1 : Low > 0;
}

static void TestClipping(BOOL bGuard, BOOL bPlane, BOOL bTransformed)
{
    unsigned int Round, i, j, k, cClipped = 0, Wrong = 0, Outside = 0, Attribute = 0, Samples = 0, Winding = 0;

    Reset();
    srand(1234);
    /* x and y keep their place, z = zv - 1 and w = zv: near plane at 1, far plane nowhere */
    Constants.projection_matrix._33 = 1.0f;
    Constants.projection_matrix._34 = 1.0f;
    Constants.projection_matrix._43 = -1.0f;
    Constants.projection_matrix._44 = 0.0f;
    if (bGuard)
    {
        Setup.guard_band[0] = -400.0f; Setup.guard_band[1] = -500.0f;
        Setup.guard_band[2] = 900.0f; Setup.guard_band[3] = 700.0f;
    }
    if (bPlane)
    {
        Settings.clipping = 1;
        Setup.clip_planes = 2;
        Constants.clip_planes[1].x = 0.5f;
        Constants.clip_planes[1].y = -0.3f;
        Constants.clip_planes[1].z = 0.2f;
        Constants.clip_planes[1].w = 0.4f;
    }
    if (bTransformed)
    {
        Settings.transformed = 1;
        PositionFormat(WINED3DFMT_R32G32B32A32_FLOAT, 4);
    }
    for (Round = 0; Round < 3000; Round++)
    {
        double c[3][4], Original;
        for (i = 0; i < 3; i++)
        {
            double x = Random(-6, 6), y = Random(-6, 6), z = bTransformed ? Random(1.2, 6) : Random(-3, 6);
            c[i][0] = x; c[i][1] = y; c[i][2] = z - 1; c[i][3] = z;
            if (bTransformed)
                Position(i, 10 + (x / z + 1) * 100, 20 + (1 - y / z) * 50, (z - 1) / z, 1 / z);
            else
                Position(i, x, y, z, 0);
            Input[i].Texture[0] = 2 * x + 1;
            Input[i].Texture[1] = z - y;
        }
        {
            double m[3][3];
            for (i = 0; i < 3; i++) { m[i][0] = c[i][0]; m[i][1] = c[i][1]; m[i][2] = c[i][3]; }
            Original = Det(m[0], m[1], m[2]);
        }
        Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
        cClipped += cCorners != 3;
        for (i = 0; i < cCorners; i++)
        {
            const float *v = Out(i);
            double w = 1.0 / v[3], x = ((v[0] - 10) / 100 - 1) * w, y = (1 - (v[1] - 20) / 50) * w;
            Outside += !(v[0] >= Setup.guard_band[0] && v[0] <= Setup.guard_band[2]
                    && v[1] >= Setup.guard_band[1] && v[1] <= Setup.guard_band[3] && v[2] >= 0 && v[2] <= 1 && v[3] > 0);
            Attribute += !Near(v[6], 2 * x + 1, 0.02) || !Near(v[7], w - y, 0.02) || !Near(v[2], (w - 1) / w, 1e-3);
        }
        for (i = 0; i < 9; i++)
        {
            for (j = 0; j < 9; j++)
            {
                double x = -0.96 + i * 0.24, y = -0.96 + j * 0.24, px = 10 + (x + 1) * 100, py = 20 + (1 - y) * 50;
                int Expected = Covered(c, x, y, bPlane ? &Constants.clip_planes[1] : NULL), Hits = 0;
                BOOL bEdge = FALSE;
                for (k = 0; k + 2 < cCorners; k += 3)
                {
                    const float *a = Out(k), *b = Out(k + 1), *d = Out(k + 2);
                    double e0 = (b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0]);
                    double e1 = (d[0] - b[0]) * (py - b[1]) - (d[1] - b[1]) * (px - b[0]);
                    double e2 = (a[0] - d[0]) * (py - d[1]) - (a[1] - d[1]) * (px - d[0]);
                    double Area = e0 + e1 + e2;
                    if (fabs(Area) < 1e-2) continue;
                    if (!i && !j) Winding += (Area < 0) != (Original > 0);
                    if (Area < 0) { e0 = -e0; e1 = -e1; e2 = -e2; }
                    if (min(e0, min(e1, e2)) > 1e-1) Hits++;
                    else if (min(e0, min(e1, e2)) > -1e-1) bEdge = TRUE;
                }
                if (Expected < 0 || bEdge) continue;
                Samples++;
                Wrong += Hits != Expected;
            }
        }
    }
    HOST_CHECK_MSG(!Wrong && !Outside && !Attribute && !Winding,
            "guard %d plane %d transformed %d: %u of %u samples wrong, %u outside, %u attributes, %u turned",
            bGuard, bPlane, bTransformed, Wrong, Samples, Outside, Attribute, Winding);
    HOST_CHECK_MSG(cClipped > 100 && Samples > 100000, "%u clipped, %u samples", cClipped, Samples);
}

static void TestVertexLimit(BOOL bClipped)
{
    static const enum xddm_primitive Primitives[] = { XDDM_TRIANGLE_LIST, XDDM_TRIANGLE_STRIP, XDDM_TRIANGLE_FAN, XDDM_LINE_LIST, XDDM_POINT_LIST };
    static BYTE Expected[ARRAY_SIZE(Corner)][64];
    static WORD Mixed[900];
    unsigned int i, k, cExpected;

    for (i = 0; i < ARRAY_SIZE(Mixed); i++)
        Mixed[i] = i * 7 % 900;
    for (i = 0; i < 2 * ARRAY_SIZE(Primitives); i++)
    {
        Reset();
        srand(99);
        for (k = 0; k < 900; k++)
            Position(k, Random(-1, 1) * (bClipped ? 2 : 1), Random(-1, 1) * (bClipped ? 2 : 1), Random(0, 1), 0);
        Draw(Primitives[i / 2], 0, 900, i & 1 ? Mixed : NULL, i & 1 ? 2 : 0, 0);
        cExpected = cCorners;
        HOST_CHECK(cExpected > 200);
        memcpy(Expected, Corner, cExpected * sizeof(*Corner));
        xddm_stream_init(&Stream, Commands, sizeof(Commands), Vertices, sizeof(Vertices), Submit, NULL);
        xddm_stream_limit_vertices(&Stream, 100);
        cMostVertices = 0;
        Draw(Primitives[i / 2], 0, 900, i & 1 ? Mixed : NULL, i & 1 ? 2 : 0, 0);
        HOST_CHECK_MSG(cMostVertices > 30 && cMostVertices <= 100, "%u: batches of %u", i, cMostVertices);
        HOST_CHECK_MSG(cCorners == cExpected && !memcmp(Expected, Corner, cExpected * sizeof(*Corner)), "%u: %u, not %u", i, cCorners, cExpected);
    }
}

static void TestClipDetails(void)
{
    unsigned int i;

    Reset();
    Position(0, 0.0f, 0.0f, 0.5f, 0);
    Position(1, 3.0f, 0.0f, 0.5f, 0);
    Position(2, 0.0f, -0.5f, 0.5f, 0);
    Input[0].Diffuse = 0xff102030;
    Input[1].Diffuse = 0x00ffffff;
    Input[2].Diffuse = 0x80000000;
    Input[1].Specular = 0xff000000;
    Setup.flat = TRUE;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK_MSG(cCorners == 6, "%u corners", cCorners);
    for (i = 0; i < cCorners; i++)
    {
        HOST_CHECK_MSG(OutDword(i, 4) == 0xff102030, "corner %u: %08x", i, (unsigned)OutDword(i, 4));
        if (Out(i)[0] == 210.0f)
            HOST_CHECK(Near(OutDword(i, 5) >> 24, 85, 1.0));
    }
    Setup.flat = FALSE;
    Input[0].Texture[0] = 0.9f;
    Input[1].Texture[0] = 0.2f;
    Input[2].Texture[0] = 0.9f;
    Setup.textures[0].wrap = 1;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    for (i = 0; i < cCorners; i++)
        if (Out(i)[0] == 210.0f)
            HOST_CHECK_MSG(Near(Out(i)[6], 1.0, 1e-3), "wrapped %f", Out(i)[6]);
    Position(2, -4.0f, 0.0f, 0.5f, 0);
    Draw(XDDM_LINE_STRIP, 0, 3, NULL, 0, 0);
    HOST_CHECK_MSG(cCorners == 4 && Out(0)[0] == 110.0f && Out(1)[0] == 210.0f && Out(2)[0] == 210.0f && Out(3)[0] == 10.0f,
            "%u line ends", cCorners);
    Draw(XDDM_POINT_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(cCorners == 1 && Out(0)[0] == 110.0f);
    Position(0, 5.0f, 0.0f, 0.5f, 0);
    Position(2, 4.0f, 1.0f, 0.5f, 0);
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(!cCorners);
    Position(0, NAN, 0.0f, 0.5f, 0);
    Position(1, 0.0f, 0.0f, 0.5f, 0);
    Position(2, 0.0f, 0.5f, 0.5f, 0);
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(!cCorners);

    Reset();
    for (i = 0; i < 9000; i++)
        Position(i, (i % 3) == 1 ? 3.0f : 0.0f, (i % 3) == 2 ? -0.5f : 0.0f, 0.5f, 0);
    Draw(XDDM_TRIANGLE_LIST, 0, 9000, NULL, 0, 0);
    HOST_CHECK_MSG(cCorners == 18000, "%u corners of many clipped triangles", cCorners);
    for (i = 0; i < 9000; i++)
        Position(i, (i % 3) == 1 && i > 6000 ? 3.0f : (i % 3) == 1 ? 0.5f : 0.0f, (i % 3) == 2 ? -0.5f : 0.0f, 0.5f, 0);
    Draw(XDDM_TRIANGLE_LIST, 0, 9000, NULL, 0, 0);
    HOST_CHECK_MSG(cCorners == 12000, "%u corners of some clipped triangles", cCorners);
}

static void TestTransformed(void)
{
    Reset();
    Settings.transformed = 1;
    PositionFormat(WINED3DFMT_R32G32B32A32_FLOAT, 4);
    Position(0, 50.0f, 60.0f, 0.25f, 0.0f);
    Position(1, 90.0f, 60.0f, 1.5f, 0.5f);
    Position(2, 50.0f, 90.0f, 0.0f, 1.0f);
    Setup.viewport.min_z = 0.5f;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(cCorners == 3 && Out(0)[0] == 50.0f && Out(0)[1] == 60.0f && Out(0)[2] == 0.25f && Out(0)[3] == 1.0f);
    HOST_CHECK(Out(1)[2] == 1.0f && Out(1)[3] == 0.5f);
}

struct Colour { double r, g, b; };

static void Normalise(double *v) { double l = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l) { v[0] /= l; v[1] /= l; v[2] /= l; } }
static double Dot(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static double Clamp(double x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

static void TestLight(unsigned int Type, BOOL bLegacy, BOOL bLocal, BOOL bPath)
{
    struct wined3d_light_constants *l = &Constants.light.lights[0];
    double p[3] = {0.2, -0.3, 0.5}, n[3] = {0.3, 0.2, -1.0}, d[3], h[3], Direction[3] = {0.1, 0.2, 1.0}, pn[3];
    double Distance, a = 1.0, t, nd, s, Diffuse, Specular, Expected[3], ExpectedSpecular;
    unsigned int i, k;
    static struct wined3d_format Normal;

    Reset();
    Element(WINED3D_FFP_NORMAL, &Normal, WINED3DFMT_R32G32B32_FLOAT, 3, Input[0].Normal);
    Settings.lighting = Settings.normal = Settings.normalize = Settings.specular_enable = 1;
    Settings.localviewer = bLocal;
    Settings.diffuse_source = bPath ? WINED3D_MCS_COLOR1 : WINED3D_MCS_MATERIAL;
    Setup.legacy_lighting = bLegacy;
    for (i = 0; i < 3; i++)
    {
        Position(i, 0.2f, -0.3f, 0.5f, 0);
        Input[i].Normal[0] = 0.3f; Input[i].Normal[1] = 0.2f; Input[i].Normal[2] = -1.0f;
        Input[i].Diffuse = 0x40ff8000;
        Input[i].Specular = 0x99000000;
    }
    Constants.light.ambient.r = 0.1f;
    Constants.material.ambient.r = Constants.material.ambient.g = 0.5f;
    Constants.material.diffuse.r = 0.7f; Constants.material.diffuse.g = 0.6f; Constants.material.diffuse.b = 0.5f; Constants.material.diffuse.a = 0.25f;
    Constants.material.specular.r = 0.8f;
    Constants.material.emissive.b = 0.05f;
    Constants.material.power = 4.0f;
    l->diffuse.r = 0.6f; l->diffuse.g = 0.5f; l->diffuse.b = 0.4f;
    l->specular.r = 0.7f;
    l->ambient.g = 0.2f;
    l->range = 5.0f; l->falloff = 2.0f;
    l->cos_half_theta = 0.98f; l->cos_half_phi = 0.8f;
    l->const_att = 0.5f; l->linear_att = 0.3f; l->quad_att = 0.1f;
    l->position.x = 0.4f; l->position.y = 0.1f; l->position.z = -1.0f; l->position.w = 1.0f;
    l->direction.x = Type == 2 ? 0.3f : 0.1f; l->direction.y = Type == 2 ? 0.4f : 0.2f; l->direction.z = Type == 2 ? -1.0f : 1.0f;
    Settings.point_light_count = Type == 0;
    Settings.spot_light_count = Type == 1;
    Settings.directional_light_count = Type == 2;
    Settings.parallel_point_light_count = Type == 3;

    Normalise(n);
    d[0] = 0.4 - p[0]; d[1] = 0.1 - p[1]; d[2] = -1.0 - p[2];
    Distance = sqrt(Dot(d, d));
    if (Type < 2)
    {
        double x = bLegacy ? (5.0 - Distance) / 5.0 : Distance;
        a = 0.5 + 0.3 * x + 0.1 * x * x;
        if (!bLegacy) a = 1.0 / a;
    }
    if (Type == 2) { d[0] = 0.3; d[1] = 0.4; d[2] = -1.0; }
    if (Type == 3) { d[0] = 0.4; d[1] = 0.1; d[2] = -1.0; }
    Normalise(d);
    if (Type == 1)
    {
        Normalise(Direction);
        t = -Dot(d, Direction);
        a *= t > 0.98 ? 1.0 : t <= 0.8 ? 0.0 : pow((t - 0.8) / 0.18, 2.0);
        HOST_CHECK(t > 0.8 && t < 0.98);
    }
    nd = Dot(n, d);
    memcpy(pn, p, sizeof(pn));
    Normalise(pn);
    for (i = 0; i < 3; i++) h[i] = d[i] - (bLocal ? pn[i] : (i == 2));
    Normalise(h);
    s = Dot(n, h);
    Diffuse = Clamp(nd) * a;
    Specular = nd > 0 && s > 0 ? pow(s, 4.0) * a : 0;
    Expected[0] = (bPath ? 1.0 : 0.7) * 0.6 * Diffuse + 0.5 * 0.1;
    Expected[1] = (bPath ? 128 / 255.0 : 0.6) * 0.5 * Diffuse + 0.5 * 0.2 * a;
    Expected[2] = (bPath ? 0 : 0.5) * 0.4 * Diffuse + 0.05;
    ExpectedSpecular = 0.8 * 0.7 * Specular;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(cCorners == 3 && nd > 0.1);
    for (k = 0; k < 3; k++)
        HOST_CHECK_MSG(Near((OutDword(0, 4) >> (16 - 8 * k)) & 0xff, Clamp(Expected[k]) * 255, 1.0), "light %u legacy %d local %d channel %u: %08x, expected %f",
                Type, bLegacy, bLocal, k, (unsigned)OutDword(0, 4), Clamp(Expected[k]) * 255);
    HOST_CHECK((OutDword(0, 4) >> 24) == 0x40);
    HOST_CHECK_MSG(Near((OutDword(0, 5) >> 16) & 0xff, Clamp(ExpectedSpecular) * 255, 1.0), "light %u legacy %d local %d specular %08x, expected %f",
            Type, bLegacy, bLocal, (unsigned)OutDword(0, 5), ExpectedSpecular * 255);
    HOST_CHECK(OutDword(0, 5) >> 24 == 0x99);
}

static void TestTextures(void)
{
    static struct wined3d_format Normal, Float3;
    double u[3] = {0.2, -0.3, 0.5}, n[3] = {0.0, 0.6, -0.8}, r[3], m;
    unsigned int i;

    Reset();
    Element(WINED3D_FFP_NORMAL, &Normal, WINED3DFMT_R32G32B32_FLOAT, 3, Input[0].Normal);
    Settings.normal = 1;
    for (i = 0; i < 3; i++)
    {
        Position(i, 0.2f, -0.3f, 0.5f, 0);
        Input[i].Normal[1] = 0.6f; Input[i].Normal[2] = -0.8f;
        Input[i].Texture[0] = 2.0f; Input[i].Texture[1] = 3.0f; Input[i].Texture[2] = 4.0f;
    }
    Settings.texcoords = 0x21;
    Settings.texgen[1] = WINED3DTSS_TCI_CAMERASPACENORMAL;
    Settings.texgen[2] = WINED3DTSS_TCI_CAMERASPACEPOSITION | 1;
    Settings.texgen[3] = WINED3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR;
    Settings.texgen[4] = WINED3DTSS_TCI_SPHEREMAP;
    Constants.texture_matrices[2]._11 = 2.0f;
    Constants.texture_matrices[2]._41 = 1.0f;
    Setup.texture_count = 5;
    for (i = 0; i < 5; i++)
    {
        Setup.textures[i].stage = i;
        Setup.textures[i].components = i == 0 || i == 4 ? 2 : 3;
        Setup.textures[i].divisor = 3;
    }
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    Normalise(u);
    m = 2 * Dot(u, n);
    for (i = 0; i < 3; i++) r[i] = u[i] - m * n[i];
    HOST_CHECK(LastStride == 24 + 13 * 4);
    HOST_CHECK(LastFvf == (0xc4 | 0x500 | (1u << 18) | (1u << 20) | (1u << 22)));
    HOST_CHECK(Out(0)[6] == 2.0f && Out(0)[7] == 3.0f && Out(0)[9] == 0.6f && Out(0)[10] == -0.8f);
    HOST_CHECK(Near(Out(0)[11], 1.4, 1e-5) && Near(Out(0)[12], -0.3, 1e-5) && Near(Out(0)[13], 0.5, 1e-5));
    HOST_CHECK(Near(Out(0)[14], r[0], 1e-5) && Near(Out(0)[15], r[1], 1e-5));
    Setup.textures[0] = Setup.textures[4];
    Setup.texture_count = 1;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    m = 2 * sqrt(r[0] * r[0] + r[1] * r[1] + (r[2] - 1) * (r[2] - 1));
    HOST_CHECK(Near(Out(0)[6], r[0] / m + 0.5, 1e-5) && Near(Out(0)[7], r[1] / m + 0.5, 1e-5));

    memset(&Setup.textures[0], 0, sizeof(Setup.textures[0]));
    Element(WINED3D_FFP_TEXCOORD0, &Float3, WINED3DFMT_R32G32B32_FLOAT, 3, Input[0].Texture);
    Constants.texture_matrices[0]._44 = 0.0f;
    Constants.texture_matrices[0]._34 = 1.0f;
    Setup.textures[0].components = 2;
    Setup.textures[0].divisor = 3;
    Setup.textures[0].projection = XDDM_PROJECTION_DIVIDE;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(LastStride == 32 && Out(0)[6] == 0.5f && Out(0)[7] == 0.75f);
    Setup.textures[0].projection = XDDM_PROJECTION_EMIT;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(LastStride == 36 && Out(0)[6] == 2.0f && Out(0)[7] == 3.0f && Out(0)[8] == 4.0f && LastFvf == (0x1c4 | (1u << 16)));
}

static void CheckFog(const char *What, double Factor)
{
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK_MSG(cCorners == 3 && Near(OutDword(0, 5) >> 24, Clamp(Factor) * 255, 1.0) && (OutDword(0, 5) & 0xffffff) == 0x123456,
            "%s: %08x, expected %f", What, (unsigned)OutDword(0, 5), Clamp(Factor) * 255);
}

static void TestFog(void)
{
    unsigned int i;

    Reset();
    for (i = 0; i < 3; i++)
    {
        Position(i, 0.3f, 0.4f, 0.5f, 0);
        Input[i].Specular = 0x77123456;
    }
    Fog.end = 1.0f; Fog.scale = 1.25f; Fog.density = 0.8f;
    CheckFog("off", 0x77 / 255.0);
    Settings.fog_mode = WINED3D_FFP_VS_FOG_FOGCOORD;
    Setup.fog_function = WINED3D_FFP_PS_FOG_LINEAR;
    CheckFog("from the program", 0x77 / 255.0);
    Settings.fog_mode = WINED3D_FFP_VS_FOG_DEPTH;
    CheckFog("linear", 0.5 * 1.25);
    Setup.fog_function = WINED3D_FFP_PS_FOG_EXP;
    CheckFog("exponential", exp(-0.4));
    Setup.fog_function = WINED3D_FFP_PS_FOG_EXP2;
    CheckFog("squared", exp(-0.16));
    Settings.fog_mode = WINED3D_FFP_VS_FOG_RANGE;
    Setup.fog_function = WINED3D_FFP_PS_FOG_LINEAR;
    CheckFog("range", (1 - sqrt(0.5)) * 1.25);
    Setup.fog_function = WINED3D_FFP_PS_FOG_OFF;
    CheckFog("in the card", 0x77 / 255.0);
    Settings.fog_mode = WINED3D_FFP_VS_FOG_DEPTH;
    Settings.pixel_fog = 1;
    Setup.fog_function = WINED3D_FFP_PS_FOG_LINEAR;
    CheckFog("table fog by w", 0.0);
    Settings.ortho_fog = 1;
    CheckFog("table fog by z", 0.5 * 1.25);
    Settings.transformed = 1;
    PositionFormat(WINED3DFMT_R32G32B32A32_FLOAT, 4);
    for (i = 0; i < 3; i++)
        Position(i, 50.0f, 60.0f, 0.4f, 2.0f);
    CheckFog("transformed by z", 0.6 * 1.25);
    Settings.ortho_fog = 0;
    CheckFog("transformed by w", 0.5 * 1.25);
}

static void TestHardware(void)
{
    static struct wined3d_format Normal;
    const float *v;

    Reset();
    Element(WINED3D_FFP_NORMAL, &Normal, WINED3DFMT_R32G32B32_FLOAT, 3, Input[0].Normal);
    Settings.normal = Settings.lighting = 1;
    Setup.hardware = TRUE;
    Position(0, 100.0f, 200.0f, 300.0f, 0);
    Position(1, NAN, 200.0f, 300.0f, 0);
    Input[0].Normal[1] = 1.0f;
    Input[0].Diffuse = 0x12345678;
    Input[0].Specular = 0x9abcdef0;
    Input[0].Texture[1] = 7.0f;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    v = Out(0);
    HOST_CHECK_MSG(cCorners == 3 && LastFvf == 0x1d2 && LastStride == 40, "format %x, size %u", (unsigned)LastFvf, (unsigned)LastStride);
    HOST_CHECK(v[0] == 100.0f && v[1] == 200.0f && v[2] == 300.0f && v[4] == 1.0f);
    HOST_CHECK(OutDword(0, 6) == 0x12345678 && OutDword(0, 7) == 0x9abcdef0 && v[9] == 7.0f);
}

static struct wined3d_vec4 FloatConstants[XDDM_PROGRAM_CONSTANTS];

static struct xddm_sample_texture Textures[XDDM_SAMPLERS];

void xddm_sample(const struct xddm_sample_texture *texture, const float *coordinates, float *out)
{
    HOST_CHECK(texture == &Textures[1] && coordinates[1] == 6.0f);
    out[0] = 0.0f;
    out[1] = 1.0f;
    out[2] = 0.0f;
    out[3] = 2.0f;
}

static struct xddm_program *Program(void)
{
    static const DWORD Code[] =
    {
        0xfffe0101,
        0x0000001f, 0x80000000, 0x900f0003,
        0x0000001f, 0x8000000a, 0x900f0001,
        0x00000001, 0xc00f0000, 0x90e40003,
        0x00000001, 0xd00f0000, 0x90e40001,
        0x00000001, 0xd00f0001, 0xa0e40000,
        0x00000001, 0xe00f0000, 0xa0e40001,
        0x00000001, 0xe0030001, 0x90e40003,
        0x00000001, 0xc00f0001, 0xa0000002,
        0x00000001, 0xc00f0002, 0xa0550002,
        0x0000ffff,
    };
    struct xddm_program *pProgram = xddm_program_create(&sm1_shader_frontend, Code, sizeof(Code));

    HOST_CHECK(pProgram && xddm_program_inputs(pProgram) == 0xa);
    return pProgram;
}

static void ProgramReset(struct xddm_program *pProgram)
{
    static struct wined3d_format Float4, Colour;
    unsigned int i;

    Reset();
    Info.use_map = 0;
    Element(3, &Float4, WINED3DFMT_R32G32B32A32_FLOAT, 4, Input[0].Position);
    Element(1, &Colour, WINED3DFMT_B8G8R8A8_UNORM, 4, &Input[0].Diffuse);
    Setup.program = pProgram;
    Setup.float_constants = FloatConstants;
    FloatConstants[0].x = 2.0f; FloatConstants[0].y = -1.0f; FloatConstants[0].z = 0.2f; FloatConstants[0].w = 0.4f;
    FloatConstants[1].x = 8.0f; FloatConstants[1].y = 6.0f; FloatConstants[1].z = 4.0f; FloatConstants[1].w = 2.0f;
    FloatConstants[2].x = 0.6f; FloatConstants[2].y = 5.0f;
    for (i = 0; i < 4; i++)
    {
        Position(i, i == 1 ? 1.0f : -1.0f, i == 2 ? 1.0f : -1.0f, 1.0f, 2.0f);
        Input[i].Diffuse = 0x40ff0080;
    }
    Setup.texture_count = 2;
    Setup.textures[0].components = 2;
    Setup.textures[1].stage = 1;
    Setup.textures[1].components = 2;
    Setup.textures[1].divisor = 3;
}

static void TestProgramTextures(void)
{
    static const DWORD Code[] =
    {
        0xfffe0300,
        0x0200001f, 0x80000000, 0xe00f0000,
        0x0200001f, 0x80000000, 0x900f0003,
        0x0200001f, 0x90000000, 0xa00f0801,
        0x0300005f, 0x800f0000, 0xa0e40001, 0xa0e40801,
        0x02000001, 0xe00f0000, 0x80e40000,
        0x0000ffff,
    };
    struct xddm_program *pProgram = xddm_program_create(&sm1_shader_frontend, Code, sizeof(Code));

    HOST_CHECK(pProgram != NULL);
    ProgramReset(pProgram);
    Setup.texture_count = 0;
    Setup.vertex_textures = Textures;
    Draw(XDDM_POINT_LIST, 0, 1, NULL, 0, 0);
    HOST_CHECK(Out(0)[0] == 110.0f && Out(0)[1] == 45.0f && Out(0)[3] == 0.5f);
    Setup.vertex_textures = NULL;
    Setup.program = NULL;
    xddm_program_destroy(pProgram);
}

static void TestProgram(void)
{
    struct xddm_program *pProgram = Program();
    unsigned int i, Bad;
    float Low;

    ProgramReset(pProgram);
    Settings.lighting = Settings.transformed = 1;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(cCorners == 3 && LastFvf == 0x2c4 && LastStride == 40);
    HOST_CHECK(Out(0)[0] == 60.0f && Out(0)[1] == 95.0f && Out(0)[2] == 0.5f && Out(0)[3] == 0.5f);
    HOST_CHECK(Out(1)[0] == 160.0f && Out(2)[1] == 45.0f);
    HOST_CHECK_MSG(OutDword(0, 4) == 0x40ff0080 && OutDword(0, 5) == 0x66ff0033, "%08x %08x", (unsigned)OutDword(0, 4), (unsigned)OutDword(0, 5));
    HOST_CHECK(Out(0)[6] == 8.0f && Out(0)[7] == 6.0f && Out(1)[8] == 1.0f && Out(1)[9] == -1.0f);

    Setup.shaded_fog = TRUE;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(OutDword(0, 5) == 0x99ff0033);
    Setup.shaded_fog = FALSE;
    Setup.fog_function = WINED3D_FFP_PS_FOG_LINEAR;
    Fog.end = 4.0f; Fog.scale = 0.25f;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(OutDword(0, 5) == 0x80ff0033);
    Settings.ortho_fog = 1;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(OutDword(0, 5) == 0xbfff0033);
    Setup.fog_function = WINED3D_FFP_PS_FOG_OFF;

    Setup.textures[0].projection = XDDM_PROJECTION_DIVIDE;
    Setup.textures[0].divisor = 2;
    Setup.textures[1].components = 4;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(LastStride == 48 && Out(0)[6] == 2.0f && Out(0)[7] == 1.5f && Out(0)[10] == 0.0f && Out(0)[11] == 1.0f);

    ProgramReset(pProgram);
    Settings.transformed = 1;
    Input[1].Position[0] = 6.0f;
    Setup.clip_planes = 1;
    Constants.clip_planes[0].x = 1.0f;
    Constants.clip_planes[0].w = 0.25f;
    Setup.viewport.min_z = 0.25f;
    Setup.viewport.max_z = 1.0f;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    for (i = Bad = 0, Low = 1000.0f; i < cCorners; i++)
    {
        Low = min(Low, Out(i)[0]);
        Bad += Out(i)[0] > 210.0f || !Near(Out(i)[2], 0.625, 1e-5) || !Near(Out(i)[8], (Out(i)[0] - 110.0f) / 50.0f, 1e-3);
    }
    HOST_CHECK_MSG(cCorners >= 6 && !Bad && Near(Low, 85.0, 1e-3), "%u corners, %u wrong, from %f", cCorners, Bad, Low);

    ProgramReset(pProgram);
    Info.use_map &= ~2u;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(cCorners == 3 && OutDword(0, 4) == 0xff000000);

    ProgramReset(pProgram);
    Setup.point_size = TRUE;
    Draw(XDDM_POINT_LIST, 0, 2, NULL, 0, 0);
    HOST_CHECK(cCorners == 2 && LastFvf == 0x2e4 && LastStride == 44 && Out(1)[0] == 160.0f && Out(1)[4] == 5.0f);
    HOST_CHECK(OutDword(1, 5) == 0x40ff0080 && OutDword(1, 6) == 0x66ff0033 && Out(1)[7] == 8.0f);
    xddm_program_destroy(pProgram);
}

static HRESULT SubmitNothing(void *pOwner, const struct xddm_batch *pBatch, DWORD *pdwError) { return S_OK; }

static void TestLayout(void)
{
    static const D3DVERTEXELEMENT9 aExpected[] =
    {
        { 0, 0, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0 },
        { 0, 4, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITION, 0 },
    };
    static const struct { enum wined3d_format_id Id; BYTE Type, Size; DWORD Cap; } aFormat[] =
    {
        { WINED3DFMT_R32_FLOAT, D3DDECLTYPE_FLOAT1, 4, 0 },
        { WINED3DFMT_R32G32_FLOAT, D3DDECLTYPE_FLOAT2, 8, 0 },
        { WINED3DFMT_R32G32B32_FLOAT, D3DDECLTYPE_FLOAT3, 12, 0 },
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
    struct xddm_program *pProgram = Program();
    static struct wined3d_format Format;
    struct xddm_vertex_layout Layout;
    static WORD awIndices[96];
    unsigned int i;

    ProgramReset(pProgram);
    HOST_CHECK(xddm_vertex_layout_init(&Layout, pProgram, &Info, 0) && Layout.count == 2 && Layout.stride == 20);
    HOST_CHECK(!memcmp(Layout.elements, aExpected, sizeof(aExpected)));
    xddm_stream_use_buffers(&Stream, awIndices, 96, 0x51);
    xddm_stream_use_declarations(&Stream);
    Stream.submit = SubmitNothing;
    Layout.handle = 0x77;
    Setup.layout = &Layout;
    Setup.program = NULL;
    Setup.hardware = TRUE;
    Info.use_map |= 1u << 15;
    Info.elements[15] = Info.elements[3];
    Info.use_map &= ~(1u << 3);
    Layout.inputs[1] = 15;
    Position(1, NAN, 5.0f, 6.0f, 7.0f);
    HOST_CHECK(xddm_vertex_draw(&Pipe, &Setup, &Stream, XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0) == S_OK);
    HOST_CHECK(Stream.stride == 20 && Stream.fvf == 0x77 && Stream.vertex_count == 3);
    HOST_CHECK(*(DWORD *)Vertices == 0x40ff0080 && *(float *)(Vertices + 4) == -1.0f && *(float *)(Vertices + 16) == 2.0f);
    HOST_CHECK(isnan(*(float *)(Vertices + 24)) && *(float *)(Vertices + 36) == 7.0f);

    Info.elements[1].instanced = true;
    Info.elements[1].divisor = 2;
    Input[2].Diffuse = 0x11223344;
    Setup.instance = 5;
    xddm_stream_flush(&Stream);
    HOST_CHECK(xddm_vertex_draw(&Pipe, &Setup, &Stream, XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0) == S_OK);
    HOST_CHECK(*(DWORD *)Vertices == 0x11223344 && *(DWORD *)(Vertices + 40) == 0x11223344 && *(float *)(Vertices + 36) == 7.0f);
    Info.elements[1].divisor = 0;
    xddm_stream_flush(&Stream);
    HOST_CHECK(xddm_vertex_draw(&Pipe, &Setup, &Stream, XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0) == S_OK);
    HOST_CHECK(*(DWORD *)(Vertices + 40) == 0x40ff0080);

    for (i = 0; i < ARRAY_SIZE(aFormat); i++)
    {
        ProgramReset(pProgram);
        Element(3, &Format, aFormat[i].Id, 4, Input[0].Position);
        HOST_CHECK_MSG(xddm_vertex_layout_init(&Layout, pProgram, &Info, aFormat[i].Cap) && Layout.elements[1].Type == aFormat[i].Type &&
                       Layout.stride == 4u + aFormat[i].Size, "format %u: type %u, size %u", i, Layout.elements[1].Type, (unsigned)Layout.stride);
        if (aFormat[i].Cap)
            HOST_CHECK_MSG(xddm_vertex_layout_init(&Layout, pProgram, &Info, ~aFormat[i].Cap) && Layout.elements[1].Type == D3DDECLTYPE_FLOAT4 &&
                           Layout.stride == 20, "format %u without support", i);
    }
    ((WORD *)Input[0].Position)[0] = 0xffff;
    ((WORD *)Input[0].Position)[1] = 0;
    Element(3, &Format, WINED3DFMT_R16G16_UNORM, 2, Input[0].Position);
    HOST_CHECK(xddm_vertex_layout_init(&Layout, pProgram, &Info, 0));
    Setup.layout = &Layout;
    Setup.program = NULL;
    Setup.hardware = TRUE;
    HOST_CHECK(xddm_vertex_draw(&Pipe, &Setup, &Stream, XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0) == S_OK);
    HOST_CHECK(*(float *)(Vertices + 4) == 1.0f && *(float *)(Vertices + 8) == 0.0f && *(float *)(Vertices + 16) == 1.0f);

    ProgramReset(pProgram);
    Info.use_map &= ~2u;
    HOST_CHECK(xddm_vertex_layout_init(&Layout, pProgram, &Info, 0) && Layout.count == 1 && Layout.elements[0].Usage == D3DDECLUSAGE_POSITION);
    Info.use_map = 0;
    HOST_CHECK(!xddm_vertex_layout_init(&Layout, pProgram, &Info, 0));
    xddm_program_destroy(pProgram);
}

static void TestDeclarationTokens(void)
{
    static const DWORD adwPacked[] = {0x20000000, 0x40040001, 0x40030003, 0xffffffff};
    static const DWORD adwStreams[] = {0x20000000, 0x40020000, 0x50010000, 0x40010007, 0x20000002, 0x500f0000, 0x50020000, 0x40050004, 0xffffffff};
    struct xddm_vertex_layout Layout;
    DWORD adw[16];

    memset(&Layout, 0, sizeof(Layout));
    Layout.count = 2;
    Layout.elements[0].Type = D3DDECLTYPE_D3DCOLOR;
    Layout.inputs[0] = 1;
    Layout.elements[1].Offset = 4;
    Layout.elements[1].Type = D3DDECLTYPE_FLOAT4;
    Layout.inputs[1] = 3;
    memset(adw, 0xcc, sizeof(adw));
    HOST_CHECK(xddm_vertex_layout_tokens(&Layout, adw, ARRAY_SIZE(adw)) == 4 && !memcmp(adw, adwPacked, sizeof(adwPacked)) && adw[4] == 0xcccccccc);
    HOST_CHECK(xddm_vertex_layout_tokens(&Layout, adw, 4) == 4 && !xddm_vertex_layout_tokens(&Layout, adw, 3));
    Layout.elements[1].Offset = 3;
    HOST_CHECK(!xddm_vertex_layout_tokens(&Layout, adw, ARRAY_SIZE(adw)));
    Layout.elements[1].Offset = 0;
    HOST_CHECK(!xddm_vertex_layout_tokens(&Layout, adw, ARRAY_SIZE(adw)));
    Layout.elements[1].Offset = 6;
    HOST_CHECK(!xddm_vertex_layout_tokens(&Layout, adw, ARRAY_SIZE(adw)));
    Layout.elements[1].Offset = 4;
    Layout.elements[1].Type = D3DDECLTYPE_UBYTE4N;
    HOST_CHECK(!xddm_vertex_layout_tokens(&Layout, adw, ARRAY_SIZE(adw)));

    memset(&Layout, 0, sizeof(Layout));
    Layout.count = 3;
    Layout.elements[0].Type = D3DDECLTYPE_FLOAT3;
    Layout.elements[1].Offset = 16;
    Layout.elements[1].Type = D3DDECLTYPE_FLOAT2;
    Layout.inputs[1] = 7;
    Layout.elements[2].Stream = 2;
    Layout.elements[2].Offset = 17 * 4;
    Layout.elements[2].Type = D3DDECLTYPE_UBYTE4;
    Layout.inputs[2] = 4;
    HOST_CHECK(xddm_vertex_layout_tokens(&Layout, adw, ARRAY_SIZE(adw)) == 9 && !memcmp(adw, adwStreams, sizeof(adwStreams)));
}

static BYTE Heap[3][256];
static struct wined3d_buffer Buffers[3];
static struct wined3d_stream_state Streams[3];

static void Bind(unsigned int Index, enum wined3d_format_id Id, unsigned int Stream, unsigned int Offset)
{
    static struct wined3d_format Formats[XDDM_PROGRAM_INPUTS];

    Buffers[Stream].resource.heap_memory = Heap[Stream];
    Streams[Stream].buffer = &Buffers[Stream];
    Element(Index, &Formats[Index], Id, 4, Heap[Stream] + Streams[Stream].offset + Offset);
    Info.elements[Index].stream_idx = Stream;
}

static void TestDirectProgram(void)
{
    static const D3DVERTEXELEMENT9 aSwapped[] =
    {
        { 0, 12, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITION, 0 },
        { 0, 40, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0 },
    };
    static const D3DVERTEXELEMENT9 aStreams[] =
    {
        { 1, 8, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0 },
        { 2, 0, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITION, 0 },
    };
    struct xddm_program *pProgram = Program();
    struct xddm_vertex_layout Layout;

    ProgramReset(pProgram);
    Streams[0].offset = 32;
    Bind(3, WINED3DFMT_R32G32B32A32_FLOAT, 0, 12);
    Bind(1, WINED3DFMT_B8G8R8A8_UNORM, 0, 40);
    Bind(9, WINED3DFMT_R32_FLOAT, 0, 0);
    HOST_CHECK(xddm_vertex_layout_direct(&Layout, pProgram, &Info, Streams, 0, FALSE));
    HOST_CHECK(Layout.count == 2 && !Layout.handle && !memcmp(Layout.elements, aSwapped, sizeof(aSwapped)));
    HOST_CHECK(Layout.inputs[0] == 3 && Layout.inputs[1] == 1 && Layout.sizes[0] == 16 && Layout.sizes[1] == 4);
    Bind(1, WINED3DFMT_B8G8R8A8_UNORM, 1, 8);
    Bind(3, WINED3DFMT_R32G32B32A32_FLOAT, 2, 0);
    HOST_CHECK(xddm_vertex_layout_direct(&Layout, pProgram, &Info, Streams, 0, FALSE));
    HOST_CHECK(Layout.count == 2 && !memcmp(Layout.elements, aStreams, sizeof(aStreams)));
    Bind(1, WINED3DFMT_B8G8R8A8_UNORM, 2, 16);
    Bind(3, WINED3DFMT_R32G32B32A32_FLOAT, 1, 20);
    HOST_CHECK(xddm_vertex_layout_direct(&Layout, pProgram, &Info, Streams, 0, FALSE));
    HOST_CHECK(Layout.elements[0].Stream == 1 && Layout.elements[1].Stream == 2 && Layout.inputs[0] == 3);
    Bind(1, WINED3DFMT_B8G8R8A8_UNORM, 0, 0);
    Bind(3, WINED3DFMT_R32G32B32A32_FLOAT, 0, 4);
    HOST_CHECK(xddm_vertex_layout_direct(&Layout, pProgram, &Info, Streams, 0, FALSE) && !Layout.handle);
    Bind(3, WINED3DFMT_R32G32B32A32_FLOAT, 2, 0);
    Bind(1, WINED3DFMT_B8G8R8A8_UNORM, 1, 10);
    HOST_CHECK(!xddm_vertex_layout_direct(&Layout, pProgram, &Info, Streams, 0, FALSE));
    Bind(1, WINED3DFMT_R16G16_SNORM, 1, 8);
    HOST_CHECK(!xddm_vertex_layout_direct(&Layout, pProgram, &Info, Streams, ~D3DDTCAPS_SHORT2N, FALSE));
    HOST_CHECK(xddm_vertex_layout_direct(&Layout, pProgram, &Info, Streams, D3DDTCAPS_SHORT2N, FALSE));
    HOST_CHECK(Layout.elements[0].Type == D3DDECLTYPE_SHORT2N && Layout.sizes[0] == 4);
    Info.use_map = 1u << 9;
    HOST_CHECK(!xddm_vertex_layout_direct(&Layout, pProgram, &Info, Streams, ~0u, FALSE));
    Streams[0].offset = 0;
    xddm_program_destroy(pProgram);
}

static BOOL Fixed(struct xddm_vertex_layout *pLayout, BOOL fPointSize)
{
    return xddm_vertex_layout_direct(pLayout, NULL, &Info, Streams, ~0u, fPointSize);
}

static void TestDirectFixed(void)
{
    static const struct { BYTE Input, Usage, UsageIndex; enum wined3d_format_id Id; BYTE Type; } aAll[] =
    {
        { WINED3D_FFP_POSITION, D3DDECLUSAGE_POSITION, 0, WINED3DFMT_R32G32B32_FLOAT, D3DDECLTYPE_FLOAT3 },
        { WINED3D_FFP_BLENDWEIGHT, D3DDECLUSAGE_BLENDWEIGHT, 0, WINED3DFMT_R32G32_FLOAT, D3DDECLTYPE_FLOAT2 },
        { WINED3D_FFP_NORMAL, D3DDECLUSAGE_NORMAL, 0, WINED3DFMT_R32G32B32_FLOAT, D3DDECLTYPE_FLOAT3 },
        { WINED3D_FFP_PSIZE, D3DDECLUSAGE_PSIZE, 0, WINED3DFMT_R32_FLOAT, D3DDECLTYPE_FLOAT1 },
        { WINED3D_FFP_DIFFUSE, D3DDECLUSAGE_COLOR, 0, WINED3DFMT_B8G8R8A8_UNORM, D3DDECLTYPE_D3DCOLOR },
        { WINED3D_FFP_SPECULAR, D3DDECLUSAGE_COLOR, 1, WINED3DFMT_B8G8R8A8_UNORM, D3DDECLTYPE_D3DCOLOR },
        { WINED3D_FFP_TEXCOORD0, D3DDECLUSAGE_TEXCOORD, 0, WINED3DFMT_R32G32_FLOAT, D3DDECLTYPE_FLOAT2 },
        { WINED3D_FFP_TEXCOORD1, D3DDECLUSAGE_TEXCOORD, 1, WINED3DFMT_R32_FLOAT, D3DDECLTYPE_FLOAT1 },
        { WINED3D_FFP_TEXCOORD2, D3DDECLUSAGE_TEXCOORD, 2, WINED3DFMT_R32G32B32_FLOAT, D3DDECLTYPE_FLOAT3 },
        { WINED3D_FFP_TEXCOORD3, D3DDECLUSAGE_TEXCOORD, 3, WINED3DFMT_R32G32B32A32_FLOAT, D3DDECLTYPE_FLOAT4 },
    };
    static const BYTE Sizes[] = {4, 8, 12, 16, 4};
    struct xddm_vertex_layout Layout;
    unsigned int i, Offset = 0;

    Reset();
    Info.use_map = 0;
    for (i = 0; i < ARRAY_SIZE(aAll); Offset += Sizes[aAll[i++].Type])
        Bind(aAll[i].Input, aAll[i].Id, 0, Offset);
    HOST_CHECK(Fixed(&Layout, TRUE) && Layout.count == ARRAY_SIZE(aAll));
    HOST_CHECK_MSG(Layout.handle == (D3DFVF_XYZB2 | D3DFVF_NORMAL | D3DFVF_PSIZE | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX4
                   | D3DFVF_TEXCOORDSIZE1(1) | D3DFVF_TEXCOORDSIZE3(2) | D3DFVF_TEXCOORDSIZE4(3)), "%#x", (unsigned)Layout.handle);
    for (i = Offset = 0; i < ARRAY_SIZE(aAll); Offset += Sizes[aAll[i++].Type])
        HOST_CHECK_MSG(Layout.elements[i].Usage == aAll[i].Usage && Layout.elements[i].UsageIndex == aAll[i].UsageIndex
                       && Layout.elements[i].Type == aAll[i].Type && Layout.elements[i].Offset == Offset
                       && Layout.inputs[i] == aAll[i].Input, "element %u", i);
    HOST_CHECK(Fixed(&Layout, FALSE) && Layout.count == ARRAY_SIZE(aAll) - 1 && !Layout.handle);

    Info.use_map = 0;
    Bind(WINED3D_FFP_POSITION, WINED3DFMT_R32G32B32_FLOAT, 0, 0);
    HOST_CHECK(Fixed(&Layout, FALSE) && Layout.handle == D3DFVF_XYZ);
    Bind(WINED3D_FFP_TEXCOORD0, WINED3DFMT_R32G32_FLOAT, 0, 12);
    HOST_CHECK(Fixed(&Layout, FALSE) && Layout.handle == (D3DFVF_XYZ | D3DFVF_TEX1));
    Bind(WINED3D_FFP_TEXCOORD0, WINED3DFMT_R32G32_FLOAT, 0, 16);
    HOST_CHECK(Fixed(&Layout, FALSE) && Layout.count == 2 && !Layout.handle);
    Bind(WINED3D_FFP_TEXCOORD0, WINED3DFMT_R32G32_FLOAT, 1, 12);
    HOST_CHECK(Fixed(&Layout, FALSE) && !Layout.handle && Layout.elements[1].Stream == 1);
    Info.use_map = 1;
    Bind(WINED3D_FFP_TEXCOORD1, WINED3DFMT_R32G32_FLOAT, 0, 12);
    HOST_CHECK(Fixed(&Layout, FALSE) && !Layout.handle);
    Info.use_map = 0;
    Bind(WINED3D_FFP_DIFFUSE, WINED3DFMT_B8G8R8A8_UNORM, 0, 0);
    HOST_CHECK(!Fixed(&Layout, FALSE));
    Bind(WINED3D_FFP_POSITION, WINED3DFMT_R32G32B32_FLOAT, 0, 4);
    HOST_CHECK(Fixed(&Layout, FALSE) && !Layout.handle);
    Info.use_map = 1;
    Bind(WINED3D_FFP_POSITION, WINED3DFMT_R32G32B32_FLOAT, 1, 0);
    HOST_CHECK(Fixed(&Layout, FALSE) && !Layout.handle);
    Bind(WINED3D_FFP_POSITION, WINED3DFMT_R32G32B32_FLOAT, 0, 0);
    Bind(WINED3D_FFP_SPECULAR, WINED3DFMT_B8G8R8A8_UNORM, 0, 12);
    Bind(WINED3D_FFP_DIFFUSE, WINED3DFMT_B8G8R8A8_UNORM, 0, 16);
    HOST_CHECK(Fixed(&Layout, FALSE) && !Layout.handle && Layout.inputs[1] == WINED3D_FFP_SPECULAR);
    Bind(WINED3D_FFP_BLENDINDICES, WINED3DFMT_R8G8B8A8_UINT, 0, 20);
    HOST_CHECK(Fixed(&Layout, FALSE) && Layout.count == 3);

    for (i = 0; i < ARRAY_SIZE(aAll); i++)
    {
        Info.use_map = 1;
        Bind(WINED3D_FFP_POSITION, WINED3DFMT_R32G32B32_FLOAT, 0, 0);
        Bind(aAll[i].Input, WINED3DFMT_R16G16_SINT, 0, 12);
        HOST_CHECK_MSG(!Fixed(&Layout, TRUE), "input %u", i);
        Bind(aAll[i].Input, aAll[i].Type == D3DDECLTYPE_D3DCOLOR ? WINED3DFMT_R8G8B8A8_UNORM : WINED3DFMT_B8G8R8A8_UNORM, 0, 12);
        HOST_CHECK_MSG(!Fixed(&Layout, TRUE), "input %u", i);
        if (aAll[i].Input == WINED3D_FFP_BLENDWEIGHT || aAll[i].Input >= WINED3D_FFP_TEXCOORD0)
            continue;
        Bind(aAll[i].Input, WINED3DFMT_R32G32B32A32_FLOAT, 0, 12);
        HOST_CHECK_MSG(!Fixed(&Layout, TRUE), "input %u", i);
    }
}

static void TestInstances(void)
{
    Reset();
    Position(0, 0.5f, 0.0f, 0.5f, 0);
    Position(1, -0.5f, 0.0f, 0.5f, 0);
    Position(2, 0.0f, 0.5f, 0.5f, 0);
    Input[1].Diffuse = 0x01020304;
    Info.elements[WINED3D_FFP_DIFFUSE].instanced = true;
    Info.elements[WINED3D_FFP_DIFFUSE].divisor = 3;
    Setup.instance = 4;
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(cCorners == 3 && OutDword(0, 4) == 0x01020304 && OutDword(2, 4) == 0x01020304);
}

static void TestPointSize(void)
{
    static struct wined3d_format Size, Normal;

    Reset();
    Setup.point_size = TRUE;
    Settings.point_size = 1;
    Constants.point.size = 10.0f;
    Constants.point.scale_const = 1.0f;
    Constants.point_clamp.min = 1.0f;
    Constants.point_clamp.max = 64.0f;
    Position(0, 0.0f, 0.3f, 0.4f, 0);
    Position(1, 0.0f, 0.0f, 0.5f, 0);
    Position(2, 5.0f, 0.0f, 0.5f, 0);
    Position(3, 0.0f, 0.5f, 0.5f, 0);
    Input[1].Diffuse = 0x01020304;
    Draw(XDDM_POINT_LIST, 0, 2, NULL, 0, 0);
    HOST_CHECK(cCorners == 2 && LastFvf == 0x1e4 && LastStride == 36);
    HOST_CHECK(Out(0)[4] == 10.0f && Out(1)[4] == 10.0f && OutDword(1, 5) == 0x01020304);
    Draw(XDDM_POINT_LIST, 0, 4, NULL, 0, 0);
    HOST_CHECK(cCorners == 3 && Out(2)[4] == 10.0f);
    Draw(XDDM_TRIANGLE_LIST, 0, 3, NULL, 0, 0);
    HOST_CHECK(LastFvf == 0x1c4 && LastStride == 32);
    Constants.modelview.not_blended.modelview_matrix._44 = 2.0f;
    Setup.clip_planes = 1;
    Constants.clip_planes[0].x = 1.0f;
    Constants.clip_planes[0].w = -0.05f;
    Position(4, 0.08f, 0.0f, 0.5f, 0);
    Position(5, 0.12f, 0.0f, 0.5f, 0);
    Draw(XDDM_POINT_LIST, 4, 2, NULL, 0, 0);
    HOST_CHECK_MSG(cCorners == 1, "%u points", cCorners);
    Constants.modelview.not_blended.modelview_matrix._44 = 1.0f;
    Setup.clip_planes = 0;
    Constants.point.scale_const = 0.0f;
    Constants.point.scale_linear = 0.5f;
    Constants.point.scale_quad = 15.0f;
    Draw(XDDM_POINT_LIST, 0, 2, NULL, 0, 0);
    HOST_CHECK_MSG(Near(Out(0)[4], 5.0, 1e-4), "size %f", Out(0)[4]);
    Constants.point_clamp.max = 4.0f;
    Draw(XDDM_POINT_LIST, 0, 2, NULL, 0, 0);
    HOST_CHECK(Out(0)[4] == 4.0f);
    Constants.point_clamp.max = 64.0f;
    Constants.point_clamp.min = 6.0f;
    Draw(XDDM_POINT_LIST, 0, 2, NULL, 0, 0);
    HOST_CHECK(Out(0)[4] == 6.0f);

    Constants.point_clamp.min = 1.0f;
    Element(WINED3D_FFP_PSIZE, &Size, WINED3DFMT_R32_FLOAT, 1, Input[0].Weights);
    Settings.per_vertex_point_size = 1;
    Input[0].Weights[0] = 20.0f;
    Draw(XDDM_POINT_LIST, 0, 2, NULL, 0, 0);
    HOST_CHECK_MSG(Near(Out(0)[4], 10.0, 1e-4), "size %f", Out(0)[4]);
    PositionFormat(WINED3DFMT_R32G32B32A32_FLOAT, 4);
    Settings.transformed = 1;
    Position(0, 50.0f, 60.0f, 0.4f, 2.0f);
    Position(1, 50.0f, 60.0f, 0.4f, 2.0f);
    Input[0].Weights[0] = 99.0f;
    Input[1].Weights[0] = 20.0f;
    Draw(XDDM_POINT_LIST, 0, 2, NULL, 0, 0);
    HOST_CHECK(Out(0)[4] == 64.0f && Out(1)[4] == 20.0f && Out(1)[7] == 0.0f);

    Settings.transformed = 0;
    PositionFormat(WINED3DFMT_R32G32B32_FLOAT, 3);
    Element(WINED3D_FFP_NORMAL, &Normal, WINED3DFMT_R32G32B32_FLOAT, 3, Input[0].Normal);
    Setup.hardware = TRUE;
    Draw(XDDM_POINT_LIST, 0, 2, NULL, 0, 0);
    HOST_CHECK(LastFvf == 0x1f2 && LastStride == 44 && Out(1)[6] == 20.0f && OutDword(1, 7) == 0x01020304);
    Setup.point_size = FALSE;
    Draw(XDDM_POINT_LIST, 0, 2, NULL, 0, 0);
    HOST_CHECK(LastFvf == 0x1d2 && LastStride == 40);
}

int main(void)
{
    TestVertexLimit(FALSE);
    TestVertexLimit(TRUE);
    unsigned int i;

    TestTransform();
    TestAssembly();
    TestIndexBuffer();
    for (i = 0; i < 4; i++)
        TestClipping(i & 1, i & 2, FALSE);
    TestClipping(FALSE, FALSE, TRUE);
    TestClipDetails();
    TestTransformed();
    for (i = 0; i < 32; i++)
        TestLight(i & 3, !!(i & 4), !!(i & 8), !!(i & 16));
    TestTextures();
    TestFog();
    TestHardware();
    TestProgram();
    TestProgramTextures();
    TestPointSize();
    TestLayout();
    TestDeclarationTokens();
    TestDirectProgram();
    TestDirectFixed();
    TestInstances();
    xddm_vertex_pipe_cleanup(&Pipe);
    return HOST_CHECK_DONE();
}
