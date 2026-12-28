/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A run of glyphs is blended as each glyph alone, with one trip to the device and one blend per color,
 *              and a driver that shows a copy of its surface hears what was drawn
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#define _rotr8(Value, Shift) ((BYTE)((BYTE)(Value) >> (Shift) | (BYTE)(Value) << (8 - (Shift))))
#include "subsystems/win/win32k/gdi/eng/bitblt.c"
#include "subsystems/win/win32k/gdi/eng/clip.c"
#include "subsystems/win/win32k/gdi/eng/engmisc.c"
#include "subsystems/win/win32k/gdi/eng/solid.c"
#include "subsystems/win/win32k/gdi/eng/sort.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>

#define W 96
#define H 20
#define GLYPHS 12

typedef enum { Alpha, Standard, Subpixel, Modes } BLEND;

DIB_FUNCTIONS DibFunctionsForBitmapFormat[BMF_8RLE + 1];
SPIVALUES gspv;
INT gcountPWO;

static ULONG Pixels[W * H], Expected[W * H];
static BYTE Masks[GLYPHS][8][3 * 8];
static ENG_GLYPH_MASK Run[GLYPHS];
static SURFACE Screen, Temporary;
static BRUSHOBJ Brush;
static EXLATEOBJ ToDest, ToRgb;
static TEXT_BLEND_CACHE Cache;
static ULONG Format, Blends, Copies, Seed = 1;

static ULONG Random(VOID)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 12) & 0xFFFF;
}

static ULONG FromRgb(ULONG Color)
{
    if (Format == BMF_8BPP)
        return (GetRValue(Color) >> 5 << 5) | (GetGValue(Color) >> 5 << 2) | (GetBValue(Color) >> 6);
    if (Format == BMF_16BPP)
        return (GetRValue(Color) >> 3 << 11) | (GetGValue(Color) >> 2 << 5) | (GetBValue(Color) >> 3);
    return (GetRValue(Color) << 16) | (GetGValue(Color) << 8) | GetBValue(Color);
}

static ULONG FASTCALL XlateToDest(PEXLATEOBJ pexlo, ULONG Color)
{
    Blends++;
    return FromRgb(Color);
}

static ULONG FASTCALL XlateToRgb(PEXLATEOBJ pexlo, ULONG Color)
{
    if (Format == BMF_8BPP)
        return RGB(Color >> 5 << 5, (Color >> 2 & 7) << 5, (Color & 3) << 6);
    if (Format == BMF_16BPP)
        return RGB(Color >> 11 << 3, (Color >> 5 & 63) << 2, (Color & 31) << 3);
    return RGB(Color >> 16 & 0xFF, Color >> 8 & 0xFF, Color & 0xFF);
}

ULONG NTAPI XLATEOBJ_iXlate(XLATEOBJ *pxlo, ULONG Color)
{
    return ((PEXLATEOBJ)pxlo)->pfnXlate((PEXLATEOBJ)pxlo, Color);
}

static ULONG BytesPerPixel(VOID)
{
    return Format == BMF_8BPP ? 1 : Format == BMF_16BPP ? 2 : 4;
}

static ULONG Get(SURFOBJ *pso, LONG x, LONG y)
{
    ULONG Pixel = 0;

    HOST_CHECK_MSG(x >= 0 && y >= 0 && x < pso->sizlBitmap.cx && y < pso->sizlBitmap.cy, "read outside at %d,%d", x, y);
    memcpy(&Pixel, (BYTE *)pso->pvScan0 + y * pso->lDelta + x * BytesPerPixel(), BytesPerPixel());
    return Pixel;
}

static VOID Put(SURFOBJ *pso, LONG x, LONG y, ULONG Pixel)
{
    HOST_CHECK_MSG(x >= 0 && y >= 0 && x < pso->sizlBitmap.cx && y < pso->sizlBitmap.cy, "write outside at %d,%d", x, y);
    memcpy((BYTE *)pso->pvScan0 + y * pso->lDelta + x * BytesPerPixel(), &Pixel, BytesPerPixel());
}

static VOID Describe(SURFACE *Surface, USHORT Type, LONG cx, LONG cy, PVOID Bits)
{
    RtlZeroMemory(Surface, sizeof(*Surface));
    Surface->SurfObj.iType = Type;
    Surface->SurfObj.iBitmapFormat = Format;
    Surface->SurfObj.sizlBitmap.cx = cx;
    Surface->SurfObj.sizlBitmap.cy = cy;
    Surface->SurfObj.pvScan0 = Surface->SurfObj.pvBits = Bits;
    Surface->SurfObj.lDelta = cx * 4;
}

PSURFACE NTAPI SURFACE_AllocSurface(USHORT iType, ULONG cx, ULONG cy, ULONG iFormat, ULONG fjBitmap, ULONG cjWidth,
                                    ULONG cjBits, PVOID pvBits)
{
    HOST_CHECK_MSG(iType == STYPE_BITMAP && iFormat == Format, "the temporary surface has the format of the device");
    Describe(&Temporary, iType, cx, cy, calloc(cx * cy, 4));
    return &Temporary;
}

VOID NTAPI GDIOBJ_vDeleteObject(POBJ pobj)
{
    HOST_CHECK_MSG(pobj == &Temporary.BaseObject, "only the temporary surface is deleted");
    free(Temporary.SurfObj.pvBits);
    Temporary.SurfObj.pvBits = NULL;
}

static BOOLEAN ColorFill(SURFOBJ *pso, RECTL *prcl, ULONG Color)
{
    LONG x, y;

    for (y = prcl->top; y < prcl->bottom; y++)
    {
        for (x = prcl->left; x < prcl->right; x++)
            Put(pso, x, y, Color);
    }
    return TRUE;
}

static BOOL Inside(CLIPOBJ *pco, LONG x, LONG y)
{
    XCLIPOBJ *Clip = (XCLIPOBJ *)pco;
    ULONG i;

    if (!pco)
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

BOOL APIENTRY EngCopyBits(SURFOBJ *psoTrg, SURFOBJ *psoSrc, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prcl, POINTL *pptl)
{
    LONG x, y;

    Copies++;
    for (y = prcl->top; y < prcl->bottom; y++)
    {
        for (x = prcl->left; x < prcl->right; x++)
        {
            if (Inside(pco, x, y))
                Put(psoTrg, x, y, Get(psoSrc, pptl->x + x - prcl->left, pptl->y + y - prcl->top));
        }
    }
    return TRUE;
}

static BYTE Channel(BLEND Mode, BYTE Back, BYTE Fore, BYTE Cover)
{
    static const BYTE Ramp[17] =
        { 0x00, 0x4d, 0x68, 0x7c, 0x8c, 0x9a, 0xa7, 0xb2, 0xbd, 0xc7, 0xd0, 0xd9, 0xe1, 0xe9, 0xf0, 0xf8, 0xff };
    LONG Level = (Cover * 16 + 128) / 256, High, Low;

    if (Mode != Standard)
    {
        if (Cover == 0 || Cover == 0xFF)
            return Cover ? Fore : Back;
        return TextDelinearize(gausTextLinear[Back] + Cover * (gausTextLinear[Fore] - gausTextLinear[Back]) / 255);
    }
    if (Back == Fore)
        return Back;
    if (Back > Fore)
    {
        High = Ramp[16 - Level] + (0xff - Ramp[16 - Level]) * Fore / 0xff;
        return Fore + (Back - Fore) * (High - Fore) / (0xff - Fore);
    }
    Low = Ramp[Level] * Fore / 0xff;
    return Fore - (Fore - Back) * (Fore - Low) / Fore;
}

/* One glyph after the other and one pixel after the other */
static VOID Draw(SURFOBJ *pso, BLEND Mode, CLIPOBJ *pco)
{
    ULONG Fore = XlateToRgb(NULL, Brush.iSolidColor), Back;
    LONG x, y;
    ULONG i;

    for (i = 0; i < GLYPHS; i++)
    {
        for (y = Run[i].rclDest.top; y < Run[i].rclDest.bottom; y++)
        {
            for (x = Run[i].rclDest.left; x < Run[i].rclDest.right; x++)
            {
                const BYTE *Mask = Run[i].pjMask + (y - Run[i].rclDest.top) * Run[i].lDelta +
                                   (x - Run[i].rclDest.left) * (Mode == Subpixel ? 3 : 1);
                BYTE Cover[3] = { Mask[0], Mask[Mode == Subpixel ? 1 : 0], Mask[Mode == Subpixel ? 2 : 0] };
                ULONG Level = (Mask[0] * 16 + 128) / 256;

                if (!Inside(pco, x, y) || !(Cover[0] | Cover[1] | Cover[2]) || (Mode == Standard && Level <= 1))
                    continue;
                if (Mode == Standard ? Level >= 16 : (Cover[0] & Cover[1] & Cover[2]) == 0xFF)
                {
                    Put(pso, x, y, Brush.iSolidColor);
                    continue;
                }
                if (Format == BMF_8BPP)
                    Cover[0] = Cover[1] = Cover[2] = (Cover[0] + Cover[1] + Cover[2] + (Mode == Subpixel)) / 3;
                Back = XlateToRgb(NULL, Get(pso, x, y));
                Put(pso, x, y, FromRgb(RGB(Channel(Mode, GetRValue(Back), GetRValue(Fore), Cover[0]),
                                           Channel(Mode, GetGValue(Back), GetGValue(Fore), Cover[1]),
                                           Channel(Mode, GetBValue(Back), GetBValue(Fore), Cover[2]))));
            }
        }
    }
}

/* Glyphs that overlap their neighbours, some of them partly outside of the surface */
static VOID MakeRun(BOOL Plain)
{
    static const BYTE Common[] = { 0, 0, 0, 0xFF, 0xFF, 0x55, 0xAA, 0x2A };
    ULONG i, j;

    for (i = 0; i < sizeof(Masks); i++)
        ((BYTE *)Masks)[i] = (Plain || Random() % 4) ? Common[Random() % 8] : (BYTE)Random();
    for (i = 0; i < GLYPHS; i++)
    {
        Run[i].pjMask = Masks[i][0];
        Run[i].lDelta = sizeof(Masks[i][0]);
        Run[i].rclDest.left = 2 + i * 7;
        Run[i].rclDest.top = 2 + Random() % 9;
        Run[i].rclDest.right = Run[i].rclDest.left + 1 + Random() % 8;
        Run[i].rclDest.bottom = Run[i].rclDest.top + 1 + Random() % 8;
    }
    for (j = 0; j < W * H; j++)
        Pixels[j] = Plain ? MAXULONG : (Random() | Random() << 16);
}

static VOID TestPixels(VOID)
{
    static const ULONG Formats[] = { BMF_8BPP, BMF_16BPP, BMF_32BPP };
    static RECTL Holes[] = { { 0, 0, 30, 9 }, { 40, 0, 90, 9 }, { 10, 9, 60, 17 } };
    static const RECTL Bounds[] = { { 5, 4, 71, 13 }, { 0, 0, 90, 17 } };
    ULONG f, Clip, Device, Cached, Pass, Shades[] = { 0x000000, 0xFFFFFF, 0x336699 };
    XCLIPOBJ xco;
    SURFACE Reference;
    BLEND Mode;

    for (f = 0; f < 3; f++)
    for (Mode = Alpha; Mode < Modes; Mode++)
    for (Clip = 0; Clip < 3; Clip++)
    for (Device = 0; Device < 2; Device++)
    for (Cached = 0; Cached < 2; Cached++)
    for (Pass = 0; Pass < 6; Pass++)
    {
        CLIPOBJ *pco = Clip ? (CLIPOBJ *)&xco : NULL;

        Format = Formats[f];
        MakeRun(FALSE);
        memcpy(Expected, Pixels, sizeof(Pixels));
        Describe(&Screen, Device ? STYPE_DEVICE : STYPE_BITMAP, W, H, Pixels);
        Describe(&Reference, STYPE_BITMAP, W, H, Expected);
        RtlZeroMemory(&xco, sizeof(xco));
        xco.Rects = Holes;
        xco.RectCount = 3;
        xco.iDirection = CD_ANY;
        xco.iDComplexity = Clip == 2 ? DC_COMPLEX : DC_RECT;
        xco.rclBounds = Bounds[Clip == 2];
        Brush.iSolidColor = FromRgb(Shades[Pass % 3]);
        gspv.uiFontSmoothingContrast = Pass < 3 ? 1400 : 2000;

        HOST_CHECK_MSG(IntEngMaskBltGlyphs(&Screen.SurfObj, Run, GLYPHS, pco, &ToDest.xlo, &ToRgb.xlo, &Brush,
                                           Mode == Subpixel, Mode == Standard, Cached ? &Cache : NULL), "a run is drawn");
        Draw(&Reference.SurfObj, Mode, pco);
        HOST_CHECK_MSG(memcmp(Pixels, Expected, sizeof(Pixels)) == 0,
                       "format %u mode %d clip %u device %u cached %u pass %u: other pixels than glyph by glyph",
                       Format, Mode, Clip, Device, Cached, Pass);
    }
}

static VOID TestCost(VOID)
{
    Format = BMF_32BPP;
    gspv.uiFontSmoothingContrast = 1400;
    Brush.iSolidColor = 0;
    MakeRun(TRUE);
    Describe(&Screen, STYPE_DEVICE, W, H, Pixels);
    Copies = 0;
    IntEngMaskBltGlyphs(&Screen.SurfObj, Run, GLYPHS, NULL, &ToDest.xlo, &ToRgb.xlo, &Brush, FALSE, FALSE, &Cache);
    HOST_CHECK_MSG(Copies == 2, "%u copies from and to the device for one run", Copies);

    MakeRun(TRUE);
    Describe(&Screen, STYPE_BITMAP, W, H, Pixels);
    Blends = 0;
    IntEngMaskBltGlyphs(&Screen.SurfObj, Run, GLYPHS, NULL, &ToDest.xlo, &ToRgb.xlo, &Brush, FALSE, FALSE, &Cache);
    HOST_CHECK_MSG(Blends < 40, "%u colors blended for three shades of black on white", Blends);
}

static VOID TestKnownBackground(VOID)
{
    static const RECTL Areas[] = { { 0, 0, W, H }, { 0, 0, 40, H }, { 0, 0, W, 5 } };
    static PDEVOBJ Device;
    SURFACE Reference;
    ULONG Area, Mode, i;
    LONG x, y;

    Format = BMF_32BPP;
    Brush.iSolidColor = 0x336699;
    gspv.uiFontSmoothingContrast = 1400;
    for (Area = 0; Area < _countof(Areas); Area++)
    for (Mode = Alpha; Mode < Modes; Mode++)
    {
        MakeRun(FALSE);
        Describe(&Screen, STYPE_DEVICE, W, H, Pixels);
        Screen.SurfObj.hdev = (HDEV)&Device;
        for (y = Areas[Area].top; y < Areas[Area].bottom; y++)
        {
            for (x = Areas[Area].left; x < Areas[Area].right; x++)
                Pixels[y * W + x] = 0xC0D0E0;
        }
        SOLID_vFill(&Screen, NULL, &Areas[Area], 0xC0D0E0);
        for (i = 0; i < 2; i++)
        {
            memcpy(Expected, Pixels, sizeof(Pixels));
            Describe(&Reference, STYPE_BITMAP, W, H, Expected);
            Copies = 0;
            HOST_CHECK_MSG(IntEngMaskBltGlyphs(&Screen.SurfObj, Run, GLYPHS, NULL, &ToDest.xlo, &ToRgb.xlo, &Brush,
                                               Mode == Subpixel, Mode == Standard, &Cache), "a run is drawn");
            Draw(&Reference.SurfObj, Mode, NULL);
            HOST_CHECK_MSG(memcmp(Pixels, Expected, sizeof(Pixels)) == 0, "area %u mode %u: other pixels", Area, Mode);
            HOST_CHECK_MSG(Copies == (Area == 0 && i == 0 ? 1 : 2), "area %u mode %u: %u copies, time %u", Area, Mode,
                           Copies, i);
        }
        SOLID_vCleanup(&Screen);
    }
}

static ULONG Shown[W * H], Untouched[W * H], Waits, Flushes;

/* A driver whose surface is a copy of the screen: only what it is told about gets there */
static VOID APIENTRY SynchronizeSurface(SURFOBJ *pso, RECTL *prcl, FLONG fl)
{
    LONG x, y;

    HOST_CHECK_MSG(pso == &Screen.SurfObj && prcl != NULL, "the driver is told the area on its surface");
    if (!(fl & DSS_FLUSH_EVENT))
    {
        Waits++;
        HOST_CHECK_MSG(memcmp(Pixels, Untouched, sizeof(Pixels)) == 0, "text is drawn before the driver is ready");
        return;
    }
    Flushes++;
    for (y = max(prcl->top, 0); y < min(prcl->bottom, H); y++)
    {
        for (x = max(prcl->left, 0); x < min(prcl->right, W); x++)
            Shown[y * W + x] = Pixels[y * W + x];
    }
}

static VOID TestShadow(VOID)
{
    static RECTL Holes[] = { { 0, 0, 30, 9 }, { 40, 0, 90, 9 }, { 10, 9, 60, 17 } };
    static PDEVOBJ Device;
    XCLIPOBJ xco;
    ULONG Clip;

    Format = BMF_32BPP;
    Brush.iSolidColor = 0x336699;
    Device.DriverFunctions.SynchronizeSurface = SynchronizeSurface;
    for (Clip = 0; Clip < 4; Clip++)
    {
        MakeRun(FALSE);
        memcpy(Shown, Pixels, sizeof(Pixels));
        memcpy(Untouched, Pixels, sizeof(Pixels));
        Describe(&Screen, STYPE_BITMAP, W, H, Pixels);
        Screen.SurfObj.hdev = (HDEV)&Device;
        Screen.flags = HOOK_SYNCHRONIZE;
        RtlZeroMemory(&xco, sizeof(xco));
        xco.Rects = Holes;
        xco.RectCount = 3;
        xco.iDirection = CD_ANY;
        xco.iDComplexity = Clip == 2 ? DC_COMPLEX : DC_RECT;
        xco.rclBounds.right = Clip == 1 ? 50 : 90;
        xco.rclBounds.bottom = Clip == 3 ? 1 : 17;
        Waits = Flushes = 0;
        HOST_CHECK_MSG(IntEngMaskBltGlyphs(&Screen.SurfObj, Run, GLYPHS, Clip ? (CLIPOBJ *)&xco : NULL, &ToDest.xlo,
                                           &ToRgb.xlo, &Brush, FALSE, FALSE, &Cache), "a run is drawn");
        HOST_CHECK_MSG((memcmp(Pixels, Untouched, sizeof(Pixels)) == 0) == (Clip == 3), "clip %u: text is drawn", Clip);
        HOST_CHECK_MSG(memcmp(Shown, Pixels, sizeof(Pixels)) == 0, "clip %u: drawn text does not reach the screen", Clip);
        HOST_CHECK_MSG(Waits == (Clip != 3) && Flushes == (Clip != 3), "clip %u: %u waits and %u flushes for one run",
                       Clip, Waits, Flushes);
    }
}

int main(void)
{
    ULONG f;

    for (f = 0; f < _countof(DibFunctionsForBitmapFormat); f++)
    {
        DibFunctionsForBitmapFormat[f].DIB_GetPixel = Get;
        DibFunctionsForBitmapFormat[f].DIB_PutPixel = Put;
        DibFunctionsForBitmapFormat[f].DIB_ColorFill = ColorFill;
    }
    ToDest.pfnXlate = XlateToDest;
    ToRgb.pfnXlate = XlateToRgb;
    TestPixels();
    TestCost();
    TestKnownBackground();
    TestShadow();
    return HOST_CHECK_DONE();
}
