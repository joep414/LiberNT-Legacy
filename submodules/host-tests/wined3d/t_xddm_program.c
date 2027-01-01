/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex shaders wined3d runs on the processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/xddm_program.c"
#include <math.h>
#include <float.h>
#include <hostcheck.h>

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }

BOOL wined3d_array_reserve(void **ppElements, SIZE_T *pCapacity, SIZE_T Count, SIZE_T Size)
{
    if (Count <= *pCapacity) return TRUE;
    *ppElements = realloc(*ppElements, Count * Size);
    *pCapacity = Count;
    return *ppElements != NULL;
}

#define XYZW 0xe4
#define WZYX 0x1b
#define XXXX 0x00
#define YYYY 0x55
#define ZZZZ 0xaa
#define WWWW 0xff
#define YZXW 0xc9
#define NEG 1
#define ABS 11
#define ABSNEG 12
#define NOT 13

enum { R = 0, V = 1, C = 2, A = 3, RAST = 4, ATTR = 5, TEXOUT = 6, I = 7, SAMPLER = 10, B = 14, AL = 15, LABEL = 18, P = 19 };

static DWORD Code[512];
static unsigned int cCode, Version;
static struct wined3d_vec4 Constants[256];
static struct wined3d_ivec4 Integers[16];
static BOOL Booleans[16];
static struct xddm_program_run Run;
static struct xddm_sample_texture Textures[XDDM_SAMPLERS];
static float LastCoordinates[4];

void xddm_sample(const struct xddm_sample_texture *texture, const float *coordinates, float *out)
{
    unsigned int i;

    memcpy(LastCoordinates, coordinates, sizeof(LastCoordinates));
    for (i = 0; i < 4; ++i)
        out[i] = 10 * (texture - Textures) + i;
}

static DWORD Register(unsigned int Type, unsigned int Index)
{
    return 0x80000000 | ((Type & 7) << 28) | ((Type & 0x18) << 8) | Index;
}

static DWORD Dst(unsigned int Type, unsigned int Index, unsigned int Mask) { return Register(Type, Index) | (Mask << 16); }
static DWORD Sat(DWORD dwDst) { return dwDst | (1 << 20); }
static DWORD Src(unsigned int Type, unsigned int Index, unsigned int Swizzle, unsigned int Modifier)
{
    return Register(Type, Index) | (Swizzle << 16) | (Modifier << 24);
}
static DWORD Rel(DWORD dwToken) { return dwToken | 0x2000; }

static void Begin(unsigned int Major, unsigned int Minor)
{
    cCode = 0;
    Version = Major;
    Code[cCode++] = 0xfffe0000 | (Major << 8) | Minor;
}

static void Op(DWORD dwOpcode, unsigned int cTokens, ...)
{
    va_list Arguments;
    unsigned int i;

    Code[cCode++] = dwOpcode | (Version >= 2 ? cTokens << 24 : 0);
    va_start(Arguments, cTokens);
    for (i = 0; i < cTokens; i++)
        Code[cCode++] = va_arg(Arguments, DWORD);
    va_end(Arguments);
}

static DWORD Bits(float f) { DWORD dw; memcpy(&dw, &f, 4); return dw; }

static struct xddm_program *Compile(void)
{
    Code[cCode++] = 0x0000ffff;
    return xddm_program_create(&sm1_shader_frontend, Code, cCode * sizeof(DWORD));
}

static BOOL Execute(void)
{
    struct xddm_program *pProgram = Compile();
    HOST_CHECK(pProgram != NULL);
    if (!pProgram) return FALSE;
    Run.constants = Constants;
    Run.integers = Integers;
    Run.booleans = Booleans;
    memset(Run.outputs, 0x7f, sizeof(Run.outputs));
    xddm_program_execute(pProgram, &Run);
    xddm_program_destroy(pProgram);
    return TRUE;
}

static BOOL Is(enum xddm_output Output, double x, double y, double z, double w)
{
    const double Expected[4] = {x, y, z, w};
    unsigned int i;

    for (i = 0; i < 4; i++)
        if (!(fabs(Run.outputs[Output][i] - Expected[i]) <= 1e-4 * max(1.0, fabs(Expected[i]))))
        {
            printf("output %u: %g %g %g %g, not %g %g %g %g\n", Output, Run.outputs[Output][0], Run.outputs[Output][1],
                   Run.outputs[Output][2], Run.outputs[Output][3], x, y, z, w);
            return FALSE;
        }
    return TRUE;
}

static void Constant(unsigned int i, float x, float y, float z, float w)
{
    Constants[i].x = x; Constants[i].y = y; Constants[i].z = z; Constants[i].w = w;
}


#define T(n) (XDDM_OUTPUT_TEXTURE + (n))

static void TestArithmetic(void)
{
    const float a[4] = {1.5f, -2.25f, 0.5f, 3.0f}, b[4] = {-4.0f, 2.0f, 0.5f, 8.0f}, c[4] = {0.25f, 10.0f, -1.0f, 2.0f};
    double e[4];
    unsigned int i;

    memcpy(&Constants[0], a, 16); memcpy(&Constants[1], b, 16); memcpy(&Constants[2], c, 16);
#define TWO(Opcode, Expression) \
    Begin(1, 1); Op(Opcode, 3, Dst(TEXOUT, 0, 15), Src(C, 0, XYZW, 0), Src(C, 1, XYZW, 0)); \
    for (i = 0; i < 4; i++) e[i] = (Expression); \
    HOST_CHECK(Execute() && Is(T(0), e[0], e[1], e[2], e[3]))
#define THREE(Opcode, Expression) \
    Begin(2, 0); Op(Opcode, 4, Dst(TEXOUT, 0, 15), Src(C, 0, XYZW, 0), Src(C, 1, XYZW, 0), Src(C, 2, XYZW, 0)); \
    for (i = 0; i < 4; i++) e[i] = (Expression); \
    HOST_CHECK(Execute() && Is(T(0), e[0], e[1], e[2], e[3]))
#define ONE(Major, Opcode, Expression) \
    Begin(Major, 0); Op(Opcode, 2, Dst(TEXOUT, 0, 15), Src(C, 0, XYZW, 0)); \
    for (i = 0; i < 4; i++) e[i] = (Expression); \
    HOST_CHECK(Execute() && Is(T(0), e[0], e[1], e[2], e[3]))
    TWO(D3DSIO_ADD, a[i] + b[i]);
    TWO(D3DSIO_SUB, a[i] - b[i]);
    TWO(D3DSIO_MUL, a[i] * b[i]);
    TWO(D3DSIO_MIN, min(a[i], b[i]));
    TWO(D3DSIO_MAX, max(a[i], b[i]));
    TWO(D3DSIO_SLT, a[i] < b[i]);
    TWO(D3DSIO_SGE, a[i] >= b[i]);
    TWO(D3DSIO_DP3, a[0] * b[0] + a[1] * b[1] + a[2] * b[2]);
    TWO(D3DSIO_DP4, a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
    THREE(D3DSIO_MAD, a[i] * b[i] + c[i]);
    THREE(D3DSIO_LRP, a[i] * b[i] + (1 - a[i]) * c[i]);
    ONE(1, D3DSIO_MOV, a[i]);
    ONE(1, D3DSIO_FRC, a[i] - floor(a[i]));
    ONE(2, D3DSIO_ABS, fabs(a[i]));
    ONE(1, D3DSIO_RCP, 1.0 / a[3]);
    ONE(1, D3DSIO_RSQ, 1.0 / sqrt(a[3]));
    ONE(2, D3DSIO_EXP, pow(2, a[3]));
    ONE(2, D3DSIO_EXPP, pow(2, a[3]));
    ONE(2, D3DSIO_LOG, log2(a[3]));
    ONE(1, D3DSIO_LOGP, log2(a[3]));

    Begin(2, 0);
    Op(D3DSIO_NRM, 2, Dst(R, 0, 15), Src(C, 0, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 0, 15), Src(R, 0, XYZW, 0));
    Op(D3DSIO_CRS, 3, Dst(TEXOUT, 1, 7), Src(C, 0, XYZW, 0), Src(C, 1, XYZW, 0));
    Op(D3DSIO_SGN, 4, Dst(TEXOUT, 2, 15), Src(C, 0, XYZW, 0), Src(R, 1, XYZW, 0), Src(R, 2, XYZW, 0));
    Op(D3DSIO_POW, 3, Dst(TEXOUT, 3, 15), Src(C, 0, YYYY, 0), Src(C, 1, YYYY, 0));
    Op(D3DSIO_SINCOS, 4, Dst(R, 1, 3), Src(C, 0, XXXX, 0), Src(C, 5, XYZW, 0), Src(C, 6, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 4, 3), Src(R, 1, XYZW, 0));
    Op(D3DSIO_DST, 3, Dst(TEXOUT, 5, 15), Src(C, 0, XYZW, 0), Src(C, 1, XYZW, 0));
    HOST_CHECK(Execute());
    e[0] = sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    HOST_CHECK(Is(T(0), a[0] / e[0], a[1] / e[0], a[2] / e[0], a[3] / e[0]));
    HOST_CHECK(Is(T(1), a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0], 1));
    HOST_CHECK(Is(T(2), 1, -1, 1, 1) && Is(T(3), 5.0625, 5.0625, 5.0625, 5.0625));
    HOST_CHECK(Is(T(4), cos(1.5), sin(1.5), 0, 1) && Is(T(5), 1, a[1] * b[1], a[2], b[3]));

    Begin(3, 0);
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_POSITION, Dst(TEXOUT, 0, 15));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD | (1 << 16), Dst(TEXOUT, 1, 3));
    Op(D3DSIO_SGN, 2, Dst(TEXOUT, 0, 15), Src(C, 0, XYZW, 0));
    Op(D3DSIO_SINCOS, 2, Dst(TEXOUT, 1, 3), Src(C, 0, XXXX, 0));
    HOST_CHECK(Execute() && Is(XDDM_OUTPUT_POSITION, 1, -1, 1, 1) && Is(T(1), cos(1.5), sin(1.5), 0, 1));
}

static void TestSpecialValues(void)
{
    Constant(0, 0, -3, 2.75f, 0);
    Constant(1, 0.5f, 0.25f, 99, 3);
    Constant(2, -1, 0.25f, 0, 3);
    Constant(3, 0.5f, -0.25f, 0, 3);
    Constant(4, 0.5f, 0.5f, 0, 500);
    Constant(5, -2.5f, 2.5f, 1.4f, -1.6f);
    Begin(2, 0);
    Op(D3DSIO_RCP, 2, Dst(TEXOUT, 0, 1), Src(C, 0, XXXX, 0));
    Op(D3DSIO_RSQ, 2, Dst(TEXOUT, 0, 2), Src(C, 0, XXXX, 0));
    Op(D3DSIO_LOG, 2, Dst(TEXOUT, 0, 4), Src(C, 0, XXXX, 0));
    Op(D3DSIO_RSQ, 2, Dst(TEXOUT, 0, 8), Src(C, 0, YYYY, 0));
    Op(D3DSIO_LIT, 2, Dst(TEXOUT, 1, 15), Src(C, 1, XYZW, 0));
    Op(D3DSIO_LIT, 2, Dst(TEXOUT, 2, 15), Src(C, 2, XYZW, 0));
    Op(D3DSIO_LIT, 2, Dst(TEXOUT, 3, 15), Src(C, 3, XYZW, 0));
    Op(D3DSIO_LIT, 2, Dst(TEXOUT, 4, 15), Src(C, 4, XYZW, 0));
    Op(D3DSIO_NRM, 2, Dst(R, 0, 15), Src(C, 0, XXXX, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 5, 15), Src(R, 0, XYZW, 0));
    Op(D3DSIO_POW, 3, Dst(TEXOUT, 6, 15), Src(C, 0, XXXX, 0), Src(C, 0, XXXX, 0));
    HOST_CHECK(Execute());
    HOST_CHECK(Run.outputs[T(0)][0] == FLT_MAX && Run.outputs[T(0)][1] == FLT_MAX && Run.outputs[T(0)][2] == -FLT_MAX);
    HOST_CHECK(fabs(Run.outputs[T(0)][3] - 1 / sqrt(3)) < 1e-5);
    HOST_CHECK(Is(T(1), 1, 0.5, 0.015625, 1) && Is(T(2), 1, 0, 0, 1) && Is(T(3), 1, 0.5, 0, 1));
    HOST_CHECK(Run.outputs[T(4)][2] > 2.9e-39f && Run.outputs[T(4)][2] < 3.0e-39f);
    HOST_CHECK(Is(T(5), 0, 0, 0, 0) && Is(T(6), 1, 1, 1, 1));

    Begin(1, 1);
    Op(D3DSIO_EXPP, 2, Dst(TEXOUT, 0, 15), Src(C, 0, ZZZZ, 0));
    HOST_CHECK(Execute() && Is(T(0), 4, 0.75, pow(2, 2.75), 1));
}

static void TestOperands(void)
{
    Constant(0, 1, 2, 3, 4);
    Constant(1, -0.5f, 0.5f, 1.5f, -2);
    Run.inputs[3][0] = 7; Run.inputs[3][1] = 8; Run.inputs[3][2] = 9; Run.inputs[3][3] = 10;
    Begin(3, 0);
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD, Dst(TEXOUT, 0, 15));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD | (1 << 16), Dst(TEXOUT, 1, 15));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD | (2 << 16), Dst(TEXOUT, 2, 15));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD | (3 << 16), Dst(TEXOUT, 3, 15));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD | (4 << 16), Dst(TEXOUT, 4, 15));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_POSITION, Dst(V, 3, 15));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 0, 15), Src(C, 0, YZXW, NEG));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 1, 15), Src(C, 1, XYZW, ABS));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 2, 15), Src(C, 1, XYZW, ABSNEG));
    Op(D3DSIO_MOV, 2, Sat(Dst(TEXOUT, 3, 15)), Src(C, 1, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(R, 0, 15), Src(V, 3, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(R, 0, 5), Src(R, 0, WZYX, 0));
    Op(D3DSIO_ADD, 3, Dst(R, 0, 15), Src(R, 0, WZYX, 0), Src(R, 0, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 4, 15), Src(R, 0, XYZW, 0));
    HOST_CHECK(Execute());
    HOST_CHECK(Is(T(0), -2, -3, -1, -4) && Is(T(1), 0.5, 0.5, 1.5, 2) && Is(T(2), -0.5, -0.5, -1.5, -2));
    HOST_CHECK(Is(T(3), 0, 0.5, 1, 0) && Is(T(4), 20, 16, 16, 20));
}

static void TestMatrices(void)
{
    static const struct { DWORD dwOpcode; unsigned int cRows, cColumns; } Cases[] =
    {
        {D3DSIO_M4x4, 4, 4}, {D3DSIO_M4x3, 3, 4}, {D3DSIO_M3x4, 4, 3}, {D3DSIO_M3x3, 3, 3}, {D3DSIO_M3x2, 2, 3},
    };
    const float v[4] = {2, 3, 5, 7};
    unsigned int i, r, c;

    memcpy(&Constants[0], v, 16);
    for (i = 1; i < 6; i++)
        Constant(i, i, i * 10 + 1, i * 0.5f, 100 - i);
    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        double e[4] = {0, 0, 0, 1};

        Begin(1, 1);
        Op(D3DSIO_MOV, 2, Dst(R, 0, 15), Src(C, 0, XYZW, 0));
        Op(Cases[i].dwOpcode, 3, Dst(R, 0, (1 << Cases[i].cRows) - 1), Src(R, 0, XYZW, 0), Src(C, 2, XYZW, 0));
        Op(D3DSIO_MOV, 2, Dst(TEXOUT, 0, 15), Src(R, 0, XYZW, 0));
        for (r = 0; r < 4; r++)
        {
            e[r] = r < Cases[i].cRows ? 0 : v[r];
            for (c = 0; r < Cases[i].cRows && c < Cases[i].cColumns; c++)
                e[r] += v[c] * (&Constants[2 + r].x)[c];
        }
        HOST_CHECK_MSG(Execute() && Is(T(0), e[0], e[1], e[2], e[3]), "matrix %u", i);
    }
    Begin(1, 1);
    Op(D3DSIO_M4x4, 3, Dst(TEXOUT, 0, 5), Src(C, 0, XYZW, 0), Src(C, 2, XYZW, 0));
    HOST_CHECK(Execute() && Is(T(0), 758, 0, 813, 1));
}

static void TestAddressing(void)
{
    unsigned int i;

    for (i = 0; i < 32; i++)
        Constant(i, i, i + 0.25f, i + 0.5f, i + 0.75f);
    Constant(2, -1.5f, 2.5f, 1.4f, 400);
    Constant(400 & 255, 1, 1, 1, 1);
    Constant((400 & 255) + 1, 1, 1, 1, 1);

    Begin(1, 1);
    Op(D3DSIO_DEF, 5, Dst(C, 9, 15), Bits(90), Bits(91), Bits(92), Bits(93));
    Op(D3DSIO_MOV, 2, Dst(A, 0, 1), Src(C, 2, XXXX, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 0, 15), Rel(Src(C, 10, XYZW, 0)));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 1, 15), Rel(Src(C, 11, XYZW, 0)));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 2, 15), Src(C, 9, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 3, 15), Rel(Src(C, 1, XYZW, 0)));
    Op(D3DSIO_MOV, 2, Dst(A, 0, 1), Src(C, 2, WWWW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 4, 15), Rel(Src(C, 1, XYZW, 0)));
    HOST_CHECK(Execute());
    HOST_CHECK(Is(T(0), 8, 8.25, 8.5, 8.75) && Is(T(1), 90, 91, 92, 93) && Is(T(2), 90, 91, 92, 93));
    HOST_CHECK(Is(T(3), 0, 0, 0, 0) && Is(T(4), 0, 0, 0, 0));

    Begin(2, 0);
    Op(D3DSIO_MOVA, 2, Dst(A, 0, 15), Src(C, 2, XYZW, 0));
    Op(D3DSIO_MOV, 3, Dst(TEXOUT, 0, 15), Rel(Src(C, 10, XYZW, 0)), Src(A, 0, XXXX, 0));
    Op(D3DSIO_MOV, 3, Dst(TEXOUT, 1, 15), Rel(Src(C, 10, XYZW, 0)), Src(A, 0, YYYY, 0));
    Op(D3DSIO_MOV, 3, Dst(TEXOUT, 2, 15), Rel(Src(C, 10, XYZW, 0)), Src(A, 0, ZZZZ, 0));
    HOST_CHECK(Execute());
    HOST_CHECK(Is(T(0), 8, 8.25, 8.5, 8.75) && Is(T(1), 13, 13.25, 13.5, 13.75) && Is(T(2), 11, 11.25, 11.5, 11.75));
}

static void TestLoops(void)
{
    unsigned int i;

    for (i = 0; i < 32; i++)
        Constant(i, i, 0, 0, 0);
    Constant(30, 0, 1, 2, 4);
    Integers[0].x = 3; Integers[0].y = 4; Integers[0].z = 2;
    Integers[1].x = 0;
    Integers[2].x = 5;

    Begin(2, 0);
    Op(D3DSIO_DEFI, 5, Dst(I, 3, 15), 2, 10, (DWORD)-1, 0);
    Op(D3DSIO_MOV, 2, Dst(R, 0, 15), Src(C, 0, XXXX, 0));
    Op(D3DSIO_MOV, 2, Dst(R, 1, 15), Src(C, 0, XXXX, 0));
    Op(D3DSIO_MOV, 2, Dst(R, 2, 15), Src(C, 0, XXXX, 0));
    Op(D3DSIO_LOOP, 2, Src(AL, 0, XYZW, 0), Src(I, 0, XYZW, 0));
    Op(D3DSIO_ADD, 4, Dst(R, 0, 15), Src(R, 0, XYZW, 0), Rel(Src(C, 0, XXXX, 0)), Src(AL, 0, XXXX, 0));
    Op(D3DSIO_LOOP, 2, Src(AL, 0, XYZW, 0), Src(I, 3, XYZW, 0));
    Op(D3DSIO_ADD, 4, Dst(R, 1, 15), Src(R, 1, XYZW, 0), Rel(Src(C, 0, XXXX, 0)), Src(AL, 0, XXXX, 0));
    Op(D3DSIO_ENDLOOP, 0);
    Op(D3DSIO_ADD, 4, Dst(R, 1, 15), Src(R, 1, XYZW, 0), Rel(Src(C, 0, XXXX, 0)), Src(AL, 0, XXXX, 0));
    Op(D3DSIO_ENDLOOP, 0);
    Op(D3DSIO_REP, 1, Src(I, 1, XYZW, 0));
    Op(D3DSIO_ADD, 3, Dst(R, 2, 15), Src(R, 2, XYZW, 0), Src(C, 30, YYYY, 0));
    Op(D3DSIO_ENDREP, 0);
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 0, 15), Src(R, 0, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 1, 15), Src(R, 1, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 2, 15), Src(R, 2, XYZW, 0));
    HOST_CHECK(Execute() && Is(T(0), 18, 18, 18, 18) && Is(T(1), 75, 75, 75, 75) && Is(T(2), 0, 0, 0, 0));

    Begin(2, 1);
    Op(D3DSIO_MOV, 2, Dst(R, 0, 15), Src(C, 30, XXXX, 0));
    Op(D3DSIO_MOV, 2, Dst(R, 1, 15), Src(C, 30, XXXX, 0));
    Op(D3DSIO_REP, 1, Src(I, 0, XYZW, 0));
    Op(D3DSIO_REP, 1, Src(I, 2, XYZW, 0));
    Op(D3DSIO_ADD, 3, Dst(R, 0, 15), Src(R, 0, XYZW, 0), Src(C, 30, YYYY, 0));
    Op(D3DSIO_BREAKC | (D3DSPC_GE << 16), 2, Src(R, 0, XXXX, 0), Src(C, 30, WWWW, 0));
    Op(D3DSIO_ENDREP, 0);
    Op(D3DSIO_ADD, 3, Dst(R, 1, 15), Src(R, 1, XYZW, 0), Src(C, 30, YYYY, 0));
    Op(D3DSIO_ENDREP, 0);
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 0, 15), Src(R, 0, XYZW, 0));
    Op(D3DSIO_REP, 1, Src(I, 2, XYZW, 0));
    Op(D3DSIO_BREAK, 0);
    Op(D3DSIO_ADD, 3, Dst(R, 1, 15), Src(R, 1, XYZW, 0), Src(C, 30, YYYY, 0));
    Op(D3DSIO_ENDREP, 0);
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 1, 15), Src(R, 1, XYZW, 0));
    HOST_CHECK(Execute() && Is(T(0), 6, 6, 6, 6) && Is(T(1), 3, 3, 3, 3));
}

static void TestBranches(void)
{
    static const struct { DWORD dwOp; double d[3]; } Compare[] =
    {
        {D3DSPC_GT, {0, 0, 1}}, {D3DSPC_EQ, {0, 1, 0}}, {D3DSPC_GE, {0, 1, 1}},
        {D3DSPC_LT, {1, 0, 0}}, {D3DSPC_NE, {1, 0, 1}}, {D3DSPC_LE, {1, 1, 0}},
    };
    unsigned int i, k;

    Constant(0, 0, 1, 2, 3);
    Constant(1, 10, 20, 30, 40);
    for (i = 0; i < 4; i++)
    {
        Booleans[0] = i & 1;
        Begin(2, 0);
        Op(D3DSIO_DEFB, 2, Dst(B, 1, 15), i >> 1);
        Op(D3DSIO_MOV, 2, Dst(R, 0, 15), Src(C, 0, XXXX, 0));
        Op(D3DSIO_IF, 1, Src(B, 0, XYZW, 0));
        Op(D3DSIO_IF, 1, Src(B, 1, XYZW, NOT));
        Op(D3DSIO_ADD, 3, Dst(R, 0, 15), Src(R, 0, XYZW, 0), Src(C, 0, YYYY, 0));
        Op(D3DSIO_ENDIF, 0);
        Op(D3DSIO_ADD, 3, Dst(R, 0, 15), Src(R, 0, XYZW, 0), Src(C, 1, XXXX, 0));
        Op(D3DSIO_ELSE, 0);
        Op(D3DSIO_ADD, 3, Dst(R, 0, 15), Src(R, 0, XYZW, 0), Src(C, 0, ZZZZ, 0));
        Op(D3DSIO_ENDIF, 0);
        Op(D3DSIO_MOV, 2, Dst(TEXOUT, 0, 15), Src(R, 0, XYZW, 0));
        k = i & 1 ? 10 + !(i >> 1) : 2;
        HOST_CHECK_MSG(Execute() && Is(T(0), k, k, k, k), "branch %u", i);
    }

    for (i = 0; i < ARRAY_SIZE(Compare); i++)
    {
        Begin(2, 1);
        Op(D3DSIO_MOV, 2, Dst(R, 0, 15), Src(C, 0, XXXX, 0));
        for (k = 0; k < 3; k++)
        {
            Op(D3DSIO_IFC | (Compare[i].dwOp << 16), 2, Src(C, 0, k * 0x55, 0), Src(C, 0, YYYY, 0));
            Op(D3DSIO_MOV, 2, Dst(R, 0, 1 << k), Src(C, 0, YYYY, 0));
            Op(D3DSIO_ENDIF, 0);
        }
        Op(D3DSIO_MOV, 2, Dst(TEXOUT, 0, 15), Src(R, 0, XYZW, 0));
        Op(D3DSIO_MOV, 2, Dst(R, 1, 15), Src(C, 0, XXXX, 0));
        Op(D3DSIO_SETP | (Compare[i].dwOp << 16), 3, Dst(P, 0, 15), Src(C, 0, XYZW, 0), Src(C, 0, YYYY, 0));
        Op(D3DSIO_MOV | D3DSHADER_INSTRUCTION_PREDICATED, 3, Dst(R, 1, 7), Src(P, 0, XYZW, 0), Src(C, 0, YYYY, 0));
        Op(D3DSIO_MOV, 2, Dst(TEXOUT, 1, 15), Src(R, 1, XYZW, 0));
        Op(D3DSIO_MOV, 2, Dst(R, 2, 15), Src(C, 0, XXXX, 0));
        Op(D3DSIO_MOV | D3DSHADER_INSTRUCTION_PREDICATED, 3, Dst(R, 2, 15), Src(P, 0, YYYY, NOT), Src(C, 0, YYYY, 0));
        Op(D3DSIO_MOV, 2, Dst(TEXOUT, 2, 15), Src(R, 2, XYZW, 0));
        Op(D3DSIO_REP, 1, Src(I, 2, XYZW, 0));
        Op(D3DSIO_ADD, 3, Dst(R, 2, 15), Src(R, 2, XYZW, 0), Src(C, 0, YYYY, 0));
        Op(D3DSIO_BREAKP, 1, Src(P, 0, YYYY, 0));
        Op(D3DSIO_ENDREP, 0);
        Op(D3DSIO_IF, 1, Src(P, 0, XXXX, NOT));
        Op(D3DSIO_ADD, 3, Dst(R, 2, 15), Src(R, 2, XYZW, 0), Src(C, 1, XXXX, 0));
        Op(D3DSIO_ENDIF, 0);
        Op(D3DSIO_MOV, 2, Dst(TEXOUT, 3, 15), Src(R, 2, XYZW, 0));
        HOST_CHECK(Execute());
        HOST_CHECK_MSG(Is(T(0), Compare[i].d[0], Compare[i].d[1], Compare[i].d[2], 0), "comparison %u", i);
        HOST_CHECK(Is(T(1), Compare[i].d[0], Compare[i].d[1], Compare[i].d[2], 0));
        k = !Compare[i].d[1];
        HOST_CHECK(Is(T(2), k, k, k, k));
        k += (Compare[i].d[1] ? 1 : 5) + (Compare[i].d[0] ? 0 : 10);
        HOST_CHECK(Is(T(3), k, k, k, k));
    }
}

static void TestCalls(void)
{
    Constant(0, 0, 1, 2, 3);
    Constant(1, 10, 20, 30, 40);
    Booleans[0] = TRUE;
    Booleans[1] = FALSE;
    Integers[0].x = 3; Integers[0].y = 0; Integers[0].z = 0;
    Begin(2, 0);
    Op(D3DSIO_MOV, 2, Dst(R, 0, 15), Src(C, 0, XXXX, 0));
    Op(D3DSIO_CALL, 1, Src(LABEL, 0, XYZW, 0));
    Op(D3DSIO_CALLNZ, 2, Src(LABEL, 1, XYZW, 0), Src(B, 0, XYZW, 0));
    Op(D3DSIO_CALLNZ, 2, Src(LABEL, 0, XYZW, 0), Src(B, 1, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 0, 15), Src(R, 0, XYZW, 0));
    Op(D3DSIO_RET, 0);
    Op(D3DSIO_LABEL, 1, Src(LABEL, 1, XYZW, 0));
    Op(D3DSIO_REP, 1, Src(I, 0, XYZW, 0));
    Op(D3DSIO_CALL, 1, Src(LABEL, 0, XYZW, 0));
    Op(D3DSIO_ENDREP, 0);
    Op(D3DSIO_ADD, 3, Dst(R, 0, 15), Src(R, 0, XYZW, 0), Src(C, 1, XXXX, 0));
    Op(D3DSIO_RET, 0);
    Op(D3DSIO_LABEL, 1, Src(LABEL, 0, XYZW, 0));
    Op(D3DSIO_ADD, 3, Dst(R, 0, 15), Src(R, 0, XYZW, 0), Src(C, 0, YYYY, 0));
    Op(D3DSIO_RET, 0);
    HOST_CHECK(Execute() && Is(T(0), 14, 14, 14, 14));
}

static void TestOutputs(void)
{
    struct xddm_program *pProgram;

    Constant(0, 0.25f, 0.5f, 0.75f, 2);
    Begin(1, 1);
    Op(D3DSIO_DCL, 2, 0x80000000, Dst(V, 5, 15));
    Op(D3DSIO_MOV, 2, Dst(RAST, 0, 15), Src(V, 5, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(RAST, 1, 15), Src(C, 0, YYYY, 0));
    Op(D3DSIO_MOV, 2, Dst(RAST, 2, 1), Src(C, 0, WWWW, 0));
    Op(D3DSIO_MOV, 2, Dst(ATTR, 0, 7), Src(C, 0, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 6, 3), Src(C, 0, XYZW, 0));
    pProgram = Compile();
    HOST_CHECK(pProgram && xddm_program_inputs(pProgram) == 1 << 5);
    HOST_CHECK(xddm_program_output(pProgram, XDDM_OUTPUT_POSITION) == 15 && xddm_program_output(pProgram, XDDM_OUTPUT_POINT_SIZE) == 1);
    HOST_CHECK(xddm_program_output(pProgram, XDDM_OUTPUT_DIFFUSE) == 7 && !xddm_program_output(pProgram, XDDM_OUTPUT_SPECULAR));
    HOST_CHECK(xddm_program_output(pProgram, T(6)) == 3 && !xddm_program_output(pProgram, T(0)));
    Run.constants = Constants;
    Run.inputs[5][0] = 4; Run.inputs[5][1] = 5; Run.inputs[5][2] = 6; Run.inputs[5][3] = 7;
    memset(Run.outputs, 0x7f, sizeof(Run.outputs));
    xddm_program_execute(pProgram, &Run);
    HOST_CHECK(Is(XDDM_OUTPUT_POSITION, 4, 5, 6, 7) && Run.outputs[XDDM_OUTPUT_FOG][0] == 0.5f && Run.outputs[XDDM_OUTPUT_POINT_SIZE][0] == 2);
    HOST_CHECK(Is(XDDM_OUTPUT_DIFFUSE, 0.25, 0.5, 0.75, 1) && Is(XDDM_OUTPUT_SPECULAR, 0, 0, 0, 0));
    HOST_CHECK(Is(T(6), 0.25, 0.5, 0, 1) && Is(T(0), 0, 0, 0, 1));
    xddm_program_destroy(pProgram);

    Begin(3, 0);
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_POSITION, Dst(TEXOUT, 4, 15));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_FOG, Dst(TEXOUT, 0, 1));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_PSIZE, Dst(TEXOUT, 0, 2));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_COLOR | (1 << 16), Dst(TEXOUT, 1, 15));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_COLOR, Dst(TEXOUT, 2, 15));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD | (7 << 16), Dst(TEXOUT, 3, 3));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD | (2 << 16), Dst(TEXOUT, 3, 12));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD | (9 << 16), Dst(TEXOUT, 5, 15));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 4, 15), Src(C, 0, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 0, 3), Src(C, 0, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 1, 15), Src(C, 0, XXXX, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 2, 15), Src(C, 0, WWWW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 3, 15), Src(C, 0, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 5, 15), Src(C, 0, XYZW, 0));
    HOST_CHECK(Execute());
    HOST_CHECK(Is(XDDM_OUTPUT_POSITION, 0.25, 0.5, 0.75, 2) && Is(XDDM_OUTPUT_SPECULAR, 0.25, 0.25, 0.25, 0.25));
    HOST_CHECK(Run.outputs[XDDM_OUTPUT_FOG][0] == 0.25f && Run.outputs[XDDM_OUTPUT_POINT_SIZE][0] == 0.5f);
    HOST_CHECK(Is(XDDM_OUTPUT_DIFFUSE, 2, 2, 2, 2) && Is(T(7), 0.25, 0.5, 0, 1) && Is(T(2), 0.75, 2, 0, 1));
    pProgram = Compile();
    HOST_CHECK(pProgram && xddm_program_output(pProgram, T(2)) == 3 && xddm_program_output(pProgram, T(7)) == 3 && !xddm_program_output(pProgram, T(1)));
    if (pProgram) xddm_program_destroy(pProgram);

    Constant(0, 16, 3, 0, 0);
    Constant(1, 100, 101, 102, 103);
    Constant(17, 7, 8, 9, 10);
    Constant(101, 1, 1, 1, 1);
    Begin(3, 0);
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD, Dst(TEXOUT, 0, 15));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD | (1 << 16), Dst(TEXOUT, 3, 15));
    Op(D3DSIO_MOVA, 2, Dst(A, 0, 15), Src(C, 0, XYZW, 0));
    Op(D3DSIO_MOV, 3, Rel(Dst(TEXOUT, 0, 15)), Src(A, 0, YYYY, 0), Src(C, 1, XYZW, 0));
    Op(D3DSIO_MOV, 3, Rel(Dst(TEXOUT, 0, 15)), Src(A, 0, XXXX, 0), Src(C, 1, XYZW, 0));
    Op(D3DSIO_MOV, 3, Rel(Dst(TEXOUT, 1, 15)), Src(A, 0, XXXX, 0), Src(C, 1, XYZW, 0));
    Op(D3DSIO_MOV, 3, Dst(TEXOUT, 0, 15), Rel(Src(C, 1, XYZW, 0)), Src(A, 0, XXXX, 0));
    HOST_CHECK(Execute() && Is(T(0), 7, 8, 9, 10) && Is(T(1), 100, 101, 102, 103));
}

static void TestTextures(void)
{
    Constant(0, 0.25f, 0.5f, 0.75f, 2.0f);
    Run.textures = Textures;
    Begin(3, 0);
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_POSITION, Dst(TEXOUT, 0, 15));
    Op(D3DSIO_DCL, 2, 0x80000000 | D3DDECLUSAGE_TEXCOORD, Dst(TEXOUT, 1, 15));
    Op(D3DSIO_DCL, 2, 0x90000000, Dst(SAMPLER, 0, 15));
    Op(D3DSIO_DCL, 2, 0x98000000, Dst(SAMPLER, 3, 15));
    Op(D3DSIO_TEXLDL, 3, Dst(R, 0, 15), Src(C, 0, XYZW, 0), Src(SAMPLER, 0, XYZW, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 0, 15), Src(R, 0, XYZW, 0));
    Op(D3DSIO_TEXLDL, 3, Dst(R, 0, 6), Src(C, 0, WZYX, 0), Src(SAMPLER, 3, WZYX, 0));
    Op(D3DSIO_MOV, 2, Dst(TEXOUT, 1, 15), Src(R, 0, XYZW, 0));
    HOST_CHECK(Execute() && Is(XDDM_OUTPUT_POSITION, 0, 1, 2, 3) && Is(T(0), 0, 32, 31, 3));
    HOST_CHECK(LastCoordinates[0] == 2.0f && LastCoordinates[1] == 0.75f && LastCoordinates[3] == 0.25f);
    Run.textures = NULL;
    HOST_CHECK(Execute() && Is(XDDM_OUTPUT_POSITION, 0, 0, 0, 1) && Is(T(0), 0, 0, 0, 1));
}

static void Refuse(const char *What)
{
    struct xddm_program *pProgram = Compile();

    HOST_CHECK_MSG(!pProgram, "%s", What);
    if (pProgram) xddm_program_destroy(pProgram);
}

static void TestMalformed(void)
{
    unsigned int i;

    Begin(2, 0); Op(D3DSIO_ENDIF, 0); Refuse("endif alone");
    Begin(2, 0); Op(D3DSIO_ELSE, 0); Refuse("else alone");
    Begin(2, 0); Op(D3DSIO_ENDLOOP, 0); Refuse("endloop alone");
    Begin(2, 0); Op(D3DSIO_IF, 1, Src(B, 0, XYZW, 0)); Refuse("open if");
    Begin(2, 0); Op(D3DSIO_IF, 1, Src(B, 0, XYZW, 0)); Op(D3DSIO_ENDREP, 0); Refuse("if closed by endrep");
    Begin(2, 0); Op(D3DSIO_REP, 1, Src(I, 0, XYZW, 0)); Op(D3DSIO_ENDIF, 0); Refuse("rep closed by endif");
    Begin(2, 0); Op(D3DSIO_MOV, 3, Dst(TEXOUT, 0, 15), Rel(Src(R, 31, XYZW, 0)), Src(A, 0, XXXX, 0)); Refuse("relative temporary");
    Begin(2, 1); Op(D3DSIO_BREAK, 0); Refuse("break outside a loop");
    Begin(2, 0); Op(D3DSIO_CALL, 1, Src(LABEL, 3, XYZW, 0)); Refuse("missing label");
    Begin(2, 0); Op(D3DSIO_MOV, 2, Dst(R, 32, 15), Src(C, 0, XYZW, 0)); Refuse("temporary 32");
    Begin(2, 0); Op(D3DSIO_MOV, 2, Dst(TEXOUT, 8, 15), Src(C, 0, XYZW, 0)); Refuse("texture coordinate 8");
    Begin(2, 0); Op(D3DSIO_MOV, 2, Dst(R, 0, 15), Src(V, 16, XYZW, 0)); Refuse("input 16");
    Begin(2, 0); Op(D3DSIO_REP, 1, Src(I, 16, XYZW, 0)); Op(D3DSIO_ENDREP, 0); Refuse("integer 16");
    Begin(2, 0); Op(D3DSIO_IF, 1, Src(B, 16, XYZW, 0)); Op(D3DSIO_ENDIF, 0); Refuse("boolean 16");
    Begin(2, 0); Op(D3DSIO_IF, 1, Src(C, 0, XYZW, 0)); Op(D3DSIO_ENDIF, 0); Refuse("condition register");
    Begin(2, 0); Op(D3DSIO_DEFI, 5, Dst(I, 16, 15), 0, 0, 0, 0); Refuse("integer definition 16");
    Begin(2, 0); Op(D3DSIO_DEFB, 2, Dst(B, 16, 15), 0); Refuse("boolean definition 16");
    Begin(3, 0); Op(D3DSIO_TEXLDL, 3, Dst(R, 0, 15), Src(C, 0, XYZW, 0), Src(SAMPLER, 4, XYZW, 0)); Refuse("sampler 4");
    Begin(3, 0); Op(D3DSIO_TEXLDL, 3, Dst(R, 0, 15), Src(C, 0, XYZW, 0), Src(C, 1, XYZW, 0)); Refuse("texture from a constant");
    Begin(3, 0); Op(D3DSIO_TEXLDL, 3, Dst(R, 0, 15), Src(SAMPLER, 0, XYZW, 0), Src(SAMPLER, 1, XYZW, 0)); Refuse("sampler as coordinates");
    Begin(3, 0); Op(D3DSIO_MOV, 2, Dst(R, 0, 15), Src(SAMPLER, 0, XYZW, 0)); Refuse("sampler as a value");
    Begin(2, 0);
    for (i = 0; i < 5; i++) Op(D3DSIO_REP, 1, Src(I, 0, XYZW, 0));
    for (i = 0; i < 5; i++) Op(D3DSIO_ENDREP, 0);
    Refuse("five loops");
    Begin(2, 0);
    for (i = 0; i < 5; i++) Op(D3DSIO_LOOP, 2, Src(AL, 0, XYZW, 0), Src(I, 0, XYZW, 0));
    for (i = 0; i < 5; i++) Op(D3DSIO_ENDLOOP, 0);
    Refuse("five counted loops");
    Begin(2, 0);
    Op(D3DSIO_CALL, 1, Src(LABEL, 0, XYZW, 0)); Op(D3DSIO_RET, 0);
    Op(D3DSIO_LABEL, 1, Src(LABEL, 0, XYZW, 0)); Op(D3DSIO_CALL, 1, Src(LABEL, 0, XYZW, 0)); Op(D3DSIO_RET, 0);
    Refuse("subroutine calling itself");
}

static void TestSemantics(void)
{
    struct xddm_program *pProgram;
    static DWORD Declared[64], Bare[64];
    BYTE Usage, Index;

    Begin(2, 0);
    Op(31, 2, (DWORD)(0x80000000 | (3 << 16) | 5), Dst(V, 4, 15));
    Op(1, 2, Dst(RAST, 0, 15), Src(V, 4, XYZW, 0));
    pProgram = Compile();
    HOST_CHECK(pProgram && xddm_program_semantic(pProgram, 4, &Usage, &Index) && Usage == WINED3D_DECL_USAGE_TEXCOORD && Index == 3);
    HOST_CHECK(!xddm_program_semantic(pProgram, 0, &Usage, &Index));
    xddm_program_destroy(pProgram);
    Begin(1, 1);
    Op(1, 2, Dst(RAST, 0, 15), Src(V, 0, XYZW, 0));
    pProgram = Compile();
    HOST_CHECK(pProgram != NULL);
    HOST_CHECK_MSG(xddm_program_inputs(pProgram) == 1, "inputs %x", (unsigned)xddm_program_inputs(pProgram));
    HOST_CHECK(xddm_program_semantic(pProgram, 0, &Usage, &Index) && Usage == WINED3D_DECL_USAGE_POSITION && !Index);
    xddm_program_destroy(pProgram);

    Begin(1, 1);
    Op(1, 2, Dst(RAST, 0, 15), Src(V, 0, XYZW, 0));
    Op(1, 2, Dst(ATTR, 0, 15), Src(V, 5, XYZW, 0));
    pProgram = Compile();
    HOST_CHECK(xddm_program_semantic(pProgram, 5, &Usage, &Index) && Usage == WINED3D_DECL_USAGE_TEXCOORD && Index == 5);
    HOST_CHECK(xddm_program_code(pProgram, Code, cCode * sizeof(DWORD), TRUE, NULL) == (cCode + 6) * sizeof(DWORD));
    memset(Declared, 0xcc, sizeof(Declared));
    HOST_CHECK(xddm_program_code(pProgram, Code, cCode * sizeof(DWORD), TRUE, Declared) == (cCode + 6) * sizeof(DWORD));
    HOST_CHECK(Declared[0] == Code[0] && Declared[1] == 31 && Declared[2] == 0x80000000 && Declared[3] == Dst(V, 0, 15));
    HOST_CHECK(Declared[4] == 31 && Declared[5] == 0x80050005 && Declared[6] == Dst(V, 5, 15));
    HOST_CHECK(!memcmp(&Declared[7], &Code[1], (cCode - 1) * sizeof(DWORD)) && Declared[cCode + 6] == 0xcccccccc);
    xddm_program_destroy(pProgram);
    pProgram = xddm_program_create(&sm1_shader_frontend, Declared, (cCode + 6) * sizeof(DWORD));
    HOST_CHECK(pProgram && xddm_program_code(pProgram, Declared, (cCode + 6) * sizeof(DWORD), TRUE, NULL) == (cCode + 6) * sizeof(DWORD));
    HOST_CHECK(xddm_program_semantic(pProgram, 5, &Usage, &Index) && Usage == WINED3D_DECL_USAGE_TEXCOORD && Index == 5);
    memset(Bare, 0xcc, sizeof(Bare));
    HOST_CHECK(xddm_program_code(pProgram, Declared, (cCode + 6) * sizeof(DWORD), FALSE, NULL) == cCode * sizeof(DWORD));
    HOST_CHECK(xddm_program_code(pProgram, Declared, (cCode + 6) * sizeof(DWORD), FALSE, Bare) == cCode * sizeof(DWORD));
    HOST_CHECK(!memcmp(Bare, Code, cCode * sizeof(DWORD)) && Bare[cCode] == 0xcccccccc);
    xddm_program_destroy(pProgram);

    Declared[1] = 0x0002fffe;
    Declared[5] = 0x80000000;
    Declared[6] = Dst(V, 0, 15);
    pProgram = xddm_program_create(&sm1_shader_frontend, Declared, (cCode + 6) * sizeof(DWORD));
    HOST_CHECK(pProgram && xddm_program_code(pProgram, Declared, (cCode + 6) * sizeof(DWORD), FALSE, Bare) == (cCode + 3) * sizeof(DWORD));
    HOST_CHECK(Bare[0] == Code[0] && Bare[1] == 0x0002fffe && !memcmp(&Bare[4], &Code[1], (cCode - 1) * sizeof(DWORD)));
    xddm_program_destroy(pProgram);
}

int main(void)
{
    TestTextures();
    TestArithmetic();
    TestSpecialValues();
    TestOperands();
    TestMatrices();
    TestAddressing();
    TestLoops();
    TestBranches();
    TestCalls();
    TestOutputs();
    TestMalformed();
    TestSemantics();
    return HOST_CHECK_DONE();
}
