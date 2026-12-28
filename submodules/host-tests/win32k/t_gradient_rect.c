/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A rectangle gradient has the color of its formula at each pixel, computes each color once, and
 *              reaches a device in one copy that never reads the screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/clip.c"
#include "subsystems/win/win32k/gdi/eng/engmisc.c"
#include "subsystems/win/win32k/gdi/eng/sort.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include "subsystems/win/win32k/gdi/eng/gradient.c"
#include <hostrt.h>

#define W 72
#define H 40

DIB_FUNCTIONS DibFunctionsForBitmapFormat[BMF_8RLE + 1];
UCHAR gajBitsPerFormat[] = { 0, 1, 4, 8, 16, 24, 32 };

static ULONG Pixels[W * H], Expected[W * H];
static SURFACE Screen, Reference, Temporary;
static struct { PALETTE Palette; PALETTEENTRY Colors[256]; } Table;
static PDEVOBJ Device;
static CLIPOBJ Trivial;
static ULONG Format, Computed, Reads, Writes, Live, Seed = 1;
static BOOL NoMemory;
static THREADINFO Thread;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    return NULL;
}

PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID)
{
    return &Thread;
}

static ULONG Random(VOID)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 12) & 0xFFFF;
}

static ULONG BitsPerPixel(VOID)
{
    return gajBitsPerFormat[Format];
}

static ULONG Get(SURFOBJ *pso, LONG x, LONG y)
{
    BYTE *Row = (BYTE *)pso->pvScan0 + y * pso->lDelta;
    ULONG Pixel = 0;

    HOST_CHECK_MSG(x >= 0 && y >= 0 && x < pso->sizlBitmap.cx && y < pso->sizlBitmap.cy, "read outside at %d,%d", x, y);
    if (Format == BMF_4BPP)
        return x & 1 ? Row[x / 2] & 15 : Row[x / 2] >> 4;
    memcpy(&Pixel, Row + x * BitsPerPixel() / 8, BitsPerPixel() / 8);
    return Pixel;
}

static VOID Put(SURFOBJ *pso, LONG x, LONG y, ULONG Pixel)
{
    BYTE *Row = (BYTE *)pso->pvScan0 + y * pso->lDelta;

    Computed++;
    HOST_CHECK_MSG(x >= 0 && y >= 0 && x < pso->sizlBitmap.cx && y < pso->sizlBitmap.cy, "write outside at %d,%d", x, y);
    if (Format == BMF_4BPP)
        Row[x / 2] = x & 1 ? (Row[x / 2] & 0xF0) | (Pixel & 15) : (Row[x / 2] & 15) | (Pixel & 15) << 4;
    else
        memcpy(Row + x * BitsPerPixel() / 8, &Pixel, BitsPerPixel() / 8);
}

ULONG NTAPI XLATEOBJ_iXlate(XLATEOBJ *pxlo, ULONG Color)
{
    if (Format == BMF_16BPP)
        return (GetRValue(Color) >> 3 << 11) | (GetGValue(Color) >> 2 << 5) | (GetBValue(Color) >> 3);
    return (GetRValue(Color) << 16) | (GetGValue(Color) << 8) | GetBValue(Color);
}

static VOID Describe(SURFACE *Surface, USHORT Type, LONG cx, LONG cy, PVOID Bits, BOOL BottomUp)
{
    RtlZeroMemory(Surface, sizeof(*Surface));
    Surface->SurfObj.iType = Type;
    Surface->SurfObj.iBitmapFormat = Format;
    Surface->SurfObj.sizlBitmap.cx = cx;
    Surface->SurfObj.sizlBitmap.cy = cy;
    Surface->SurfObj.hdev = (HDEV)&Device;
    Surface->SurfObj.pvBits = Bits;
    Surface->SurfObj.lDelta = BottomUp ? -cx * 4 : cx * 4;
    Surface->SurfObj.pvScan0 = Bits && BottomUp ? (BYTE *)Bits + (cy - 1) * cx * 4 : Bits;
    *(PPALETTE *)&Surface->ppal = &Table.Palette;
}

PSURFACE NTAPI SURFACE_AllocSurface(USHORT iType, ULONG cx, ULONG cy, ULONG iFormat, ULONG fjBitmap, ULONG cjWidth,
                                    ULONG cjBits, PVOID pvBits)
{
    HOST_CHECK_MSG(iType == STYPE_BITMAP && iFormat == Format, "the temporary surface has the format of the device");
    HOST_CHECK_MSG(cx <= W && cy <= H, "a temporary surface of %u x %u for a screen of %u x %u", cx, cy, W, H);
    if (NoMemory)
        return NULL;
    Live++;
    Describe(&Temporary, iType, cx, cy, calloc(cx * cy, 4), FALSE);
    return &Temporary;
}

VOID NTAPI GDIOBJ_vDeleteObject(POBJ pobj)
{
    HOST_CHECK_MSG(pobj == &Temporary.BaseObject && Live == 1, "the temporary surface is deleted once");
    Live--;
    free(Temporary.SurfObj.pvBits);
}

PVOID APIENTRY EngAllocMem(ULONG Flags, ULONG Size, ULONG Tag)
{
    return calloc(1, Size);
}

VOID APIENTRY EngFreeMem(PVOID Memory)
{
    free(Memory);
}

HBITMAP APIENTRY EngCreateBitmap(SIZEL Size, LONG Width, ULONG iFormat, ULONG Flags, PVOID Bits)
{
    return SURFACE_AllocSurface(STYPE_BITMAP, Size.cx, Size.cy, iFormat, 0, 0, 0, NULL) ? (HBITMAP)&Temporary : NULL;
}

SURFOBJ *APIENTRY EngLockSurface(HSURF hsurf)
{
    return &Temporary.SurfObj;
}

VOID APIENTRY EngUnlockSurface(SURFOBJ *pso)
{
}

BOOL APIENTRY EngDeleteSurface(HSURF hsurf)
{
    GDIOBJ_vDeleteObject(&Temporary.BaseObject);
    return TRUE;
}

static BOOL Inside(CLIPOBJ *pco, LONG x, LONG y)
{
    XCLIPOBJ *Clip = (XCLIPOBJ *)pco;
    ULONG i;

    if (!pco || pco->iDComplexity == DC_TRIVIAL)
        return TRUE;
    if (x < pco->rclBounds.left || x >= pco->rclBounds.right || y < pco->rclBounds.top || y >= pco->rclBounds.bottom)
        return FALSE;
    if (pco->iDComplexity != DC_COMPLEX)
        return TRUE;
    for (i = 0; i < Clip->RectCount; i++)
    {
        if (x >= Clip->Rects[i].left && x < Clip->Rects[i].right && y >= Clip->Rects[i].top && y < Clip->Rects[i].bottom)
            return TRUE;
    }
    return FALSE;
}

static BOOL APIENTRY DriverCopy(SURFOBJ *psoTrg, SURFOBJ *psoSrc, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prcl, POINTL *pptl)
{
    SURFOBJ To = *psoTrg, From = *psoSrc;
    ULONG Before = Computed;
    LONG x, y;

    if (psoSrc == &Screen.SurfObj)
        Reads++;
    else
        Writes++;
    if (!To.pvScan0)
        To = Reference.SurfObj, To.pvScan0 = Pixels, To.lDelta = W * 4;
    if (!From.pvScan0)
        From = Reference.SurfObj, From.pvScan0 = Pixels, From.lDelta = W * 4;
    for (y = prcl->top; y < prcl->bottom; y++)
    {
        for (x = prcl->left; x < prcl->right; x++)
        {
            if (Inside(pco, x, y))
                Put(&To, x, y, Get(&From, pptl->x + x - prcl->left, pptl->y + y - prcl->top));
        }
    }
    Computed = Before;
    return TRUE;
}

BOOL APIENTRY EngCopyBits(SURFOBJ *psoTrg, SURFOBJ *psoSrc, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prcl, POINTL *pptl)
{
    return DriverCopy(psoTrg, psoSrc, pco, pxlo, prcl, pptl);
}

static ULONG Blend(ULONG First, ULONG Last, LONGLONG Position, LONGLONG Length)
{
    return (ULONG)((First * (Length - Position) + Last * Position) / Length);
}

static VOID Draw(TRIVERTEX *v, BOOL Horizontal, CLIPOBJ *pco, POINTL Origin)
{
    LONGLONG Length = Horizontal ? v[1].x - v[0].x : v[1].y - v[0].y, Position;
    LONG Top = min(v[0].y, v[1].y), Bottom = max(v[0].y, v[1].y), Left = min(v[0].x, v[1].x), Right = max(v[0].x, v[1].x);
    GRADIENT_OUT Out = { 0 };
    LONG x, y;

    Out.psoOutput = &Reference.SurfObj;
    Out.ptlDitherOrg = Origin;
    Out.bInverse = Format <= BMF_8BPP;
    Out.bAlpha = Format == BMF_32BPP;
    if (Out.bInverse)
        GradientCreateInverseTable(&Table.Palette, Out.ajInverse);
    for (y = max(Top, 0); y < min(Bottom, H); y++)
    {
        for (x = max(Left, 0); x < min(Right, W); x++)
        {
            if (!Inside(pco, x, y))
                continue;
            Position = Horizontal ? x - v[0].x : y - v[0].y;
            GradientPutPixel(&Out, x, y, Blend(v[0].Red, v[1].Red, Position, Length),
                             Blend(v[0].Green, v[1].Green, Position, Length), Blend(v[0].Blue, v[1].Blue, Position, Length),
                             Blend(v[0].Alpha, v[1].Alpha, Position, Length));
        }
    }
}

static VOID MakeVertex(TRIVERTEX *Vertex, LONG x, LONG y)
{
    Vertex->x = x;
    Vertex->y = y;
    Vertex->Red = Random();
    Vertex->Green = Random();
    Vertex->Blue = Random();
    Vertex->Alpha = Random();
}

static VOID TestPixels(VOID)
{
    static const ULONG Formats[] = { BMF_4BPP, BMF_8BPP, BMF_16BPP, BMF_24BPP, BMF_32BPP };
    static RECTL Holes[] = { { 0, 0, 30, 9 }, { 40, 0, 70, 9 }, { 10, 9, 60, 37 } };
    static const RECTL Whole = { 0, 0, W, H }, Part = { 5, 4, 61, 33 };
    static const RECT Areas[] = { { 0, 0, W, H }, { 3, 2, 68, 39 }, { -900, -70, 2000, 500 }, { 20, 6, 21, 30 },
                                  { 7, 11, 64, 12 }, { -40, 5, 9, 300 }, { 33, 38, 35, 40 } };
    ULONG f, Clip, Area, i, Kind;
    GRADIENT_RECT Mesh = { 0, 1 }, Swapped = { 1, 0 };
    RECTL Extents = { 0, 0, W, H };
    TRIVERTEX v[2];
    XCLIPOBJ xco;
    POINTL Origin;
    BOOL Horizontal;

    for (f = 0; f < _countof(Formats); f++)
    for (Horizontal = 0; Horizontal < 2; Horizontal++)
    for (Clip = 0; Clip < 3; Clip++)
    for (Kind = 0; Kind < 3; Kind++)
    for (Area = 0; Area < _countof(Areas); Area++)
    {
        Format = Formats[f];
        Origin.x = Random() % 40 - 20;
        Origin.y = Random() % 40 - 20;
        for (i = 0; i < W * H; i++)
            Pixels[i] = Random() | Random() << 16;
        memcpy(Expected, Pixels, sizeof(Pixels));
        Describe(&Reference, STYPE_BITMAP, W, H, Expected, Kind == 2);
        Describe(&Screen, Kind == 1 ? STYPE_DEVICE : STYPE_BITMAP, W, H, Kind == 1 ? NULL : Pixels, Kind == 2);
        Screen.flags = HOOK_COPYBITS;
        MakeVertex(&v[0], Areas[Area].left, Areas[Area].top);
        MakeVertex(&v[1], Areas[Area].right, Areas[Area].bottom);
        RtlZeroMemory(&xco, sizeof(xco));
        xco.Rects = Clip == 2 ? Holes : &xco.rclBounds;
        xco.RectCount = Clip == 2 ? 3 : 1;
        xco.iDirection = CD_ANY;
        xco.iDComplexity = Clip == 2 ? DC_COMPLEX : DC_RECT;
        xco.rclBounds = Clip == 1 ? Part : Whole;
        Reads = Writes = 0;

        HOST_CHECK_MSG(EngGradientFill(&Screen.SurfObj, (CLIPOBJ *)&xco, NULL, v, 2, Area & 1 ? &Swapped : &Mesh, 1,
                                       &Extents, &Origin, Horizontal ? GRADIENT_FILL_RECT_H : GRADIENT_FILL_RECT_V),
                       "a gradient is drawn");
        Draw(v, Horizontal, (CLIPOBJ *)&xco, Origin);
        HOST_CHECK_MSG(memcmp(Pixels, Expected, sizeof(Pixels)) == 0,
                       "format %u horizontal %d clip %u kind %u area %u: other pixels than the formula",
                       Format, Horizontal, Clip, Kind, Area);
        HOST_CHECK_MSG(Live == 0, "a temporary surface is left");
        HOST_CHECK_MSG(Reads == 0, "format %u area %u: the screen is read %u times", Format, Area, Reads);
        HOST_CHECK_MSG(Writes <= (Kind == 1), "format %u area %u: %u copies to the device", Format, Area, Writes);
    }
}

static VOID TestCost(VOID)
{
    static const struct { ULONG Format, Period; } Dithers[] = { { BMF_8BPP, 16 }, { BMF_16BPP, 4 }, { BMF_32BPP, 1 } };
    GRADIENT_RECT Mesh = { 0, 1 };
    RECTL Extents = { 0, 0, W, H };
    POINTL Origin = { 0, 0 };
    TRIVERTEX v[2];
    XCLIPOBJ xco;
    ULONG f, Horizontal, Most;

    MakeVertex(&v[0], 0, 0);
    MakeVertex(&v[1], W, H);
    RtlZeroMemory(&xco, sizeof(xco));
    xco.iDComplexity = DC_RECT;
    xco.rclBounds = Extents;
    xco.Rects = &xco.rclBounds;
    xco.RectCount = 1;
    for (f = 0; f < _countof(Dithers); f++)
    for (Horizontal = 0; Horizontal < 2; Horizontal++)
    {
        Format = Dithers[f].Format;
        Describe(&Screen, STYPE_BITMAP, W, H, Pixels, FALSE);
        Computed = 0;
        EngGradientFill(&Screen.SurfObj, (CLIPOBJ *)&xco, NULL, v, 2, &Mesh, 1, &Extents, &Origin,
                        Horizontal ? GRADIENT_FILL_RECT_H : GRADIENT_FILL_RECT_V);
        Most = (Horizontal ? W : H) * Dithers[f].Period;
        HOST_CHECK_MSG(Computed <= Most, "format %u horizontal %u: %u colors computed, %u are different",
                       Format, Horizontal, Computed, Most);
    }
}

static VOID TestFailures(VOID)
{
    GRADIENT_RECT Mesh = { 0, 1 };
    RECTL Extents = { 0, 0, W, H };
    POINTL Origin = { 0, 0 };
    TRIVERTEX v[2];

    Format = BMF_32BPP;
    MakeVertex(&v[0], 0, 0);
    MakeVertex(&v[1], W, H);
    Describe(&Screen, STYPE_DEVICE, W, H, NULL, FALSE);
    Reads = Writes = 0;
    HOST_CHECK_MSG(!IntEngGradientFillRect(&Screen.SurfObj, &Trivial, NULL, v, 2, &Mesh, &Extents, &Origin, TRUE),
                   "a device that cannot copy has no gradient");
    Screen.flags = HOOK_COPYBITS;
    NoMemory = TRUE;
    HOST_CHECK_MSG(!IntEngGradientFillRect(&Screen.SurfObj, &Trivial, NULL, v, 2, &Mesh, &Extents, &Origin, TRUE),
                   "no memory is reported");
    NoMemory = FALSE;
    HOST_CHECK_MSG(Reads == 0 && Writes == 0 && Live == 0, "a gradient that fails leaves nothing behind");
}

int main(void)
{
    ULONG f, i;

    for (f = 0; f < _countof(DibFunctionsForBitmapFormat); f++)
    {
        DibFunctionsForBitmapFormat[f].DIB_GetPixel = Get;
        DibFunctionsForBitmapFormat[f].DIB_PutPixel = Put;
    }
    Table.Palette.flFlags = PAL_INDEXED | PAL_BGR;
    Table.Palette.NumColors = 16;
    Table.Palette.IndexedColors = Table.Colors;
    for (i = 0; i < 16; i++)
    {
        Table.Colors[i].peRed = i & 1 ? (i & 8 ? 255 : 128) : 0;
        Table.Colors[i].peGreen = i & 2 ? (i & 8 ? 255 : 128) : 0;
        Table.Colors[i].peBlue = i & 4 ? (i & 8 ? 255 : 128) : 0;
    }
    Device.DriverFunctions.CopyBits = DriverCopy;
    Trivial.iDComplexity = DC_TRIVIAL;
    Trivial.rclBounds.right = W;
    Trivial.rclBounds.bottom = H;
    TestPixels();
    TestCost();
    TestFailures();
    return HOST_CHECK_DONE();
}
