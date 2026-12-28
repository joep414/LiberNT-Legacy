/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the pixels of scaled pictures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>

#define ROWS 8
#define MAX_COLUMNS 24
#define GREY(v) (0xFF000000 | (ARGB)(v) * 0x010101)

static BOOL HasSse2;

static const BYTE Impulse[24] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255 };
static const BYTE Up[6] = { 0, 0, 255 };

static GpBitmap *MakeBitmap(INT Width, INT Height, PixelFormat Format, ARGB *Bits)
{
    GpBitmap *Bitmap = NULL;
    GpStatus Status = GdipCreateBitmapFromScan0(Width, Height, Bits ? Width * 4 : 0, Format, (BYTE *)Bits, &Bitmap);

    ok(Status == Ok && Bitmap != NULL, "GdipCreateBitmapFromScan0 returned %d\n", Status);
    return Bitmap;
}

static GpGraphics *MakeGraphics(GpBitmap *Bitmap, InterpolationMode Mode, PixelOffsetMode Offset, CompositingMode Compositing)
{
    GpGraphics *Graphics = NULL;

    ok_int(GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics), Ok);
    ok_int(GdipSetInterpolationMode(Graphics, Mode), Ok);
    ok_int(GdipSetPixelOffsetMode(Graphics, Offset), Ok);
    ok_int(GdipSetCompositingMode(Graphics, Compositing), Ok);
    return Graphics;
}

static GpImageAttributes *MakeAttributes(WrapMode Wrap)
{
    GpImageAttributes *Attributes = NULL;

    ok_int(GdipCreateImageAttributes(&Attributes), Ok);
    ok_int(GdipSetImageAttributesWrapMode(Attributes, Wrap, 0, FALSE), Ok);
    return Attributes;
}

static GpStatus Draw(GpGraphics *Graphics, GpBitmap *Bitmap, REAL X, REAL Y, REAL Width, REAL Height, REAL SourceX,
                     REAL SourceY, REAL SourceWidth, REAL SourceHeight, WrapMode Wrap)
{
    GpImageAttributes *Attributes = MakeAttributes(Wrap);
    GpStatus Status = GdipDrawImageRectRect(Graphics, (GpImage *)Bitmap, X, Y, Width, Height, SourceX, SourceY,
                                            SourceWidth, SourceHeight, UnitPixel, Attributes, NULL, NULL);

    GdipDisposeImageAttributes(Attributes);
    return Status;
}

static BOOL IsNear(ARGB One, ARGB Two, INT Tolerance)
{
    INT Shift;

    for (Shift = 0; Shift < 32; Shift += 8)
        if (abs((INT)((One >> Shift) & 0xFF) - (INT)((Two >> Shift) & 0xFF)) > Tolerance)
            return FALSE;
    return TRUE;
}

static void CheckRow(INT Line, const BYTE *Row, INT Width, INT SourceX, INT SourceWidth, INT TargetWidth,
                     InterpolationMode Mode, PixelOffsetMode Offset, WrapMode Wrap, const BYTE *Values, const BYTE *Alphas)
{
    ARGB Source[MAX_COLUMNS * ROWS], Target[MAX_COLUMNS * ROWS];
    GpBitmap *From, *To;
    GpGraphics *Graphics;
    INT i;

    for (i = 0; i < Width * ROWS; i++)
        Source[i] = GREY(Row[i % Width]);
    memset(Target, 0, sizeof(Target));
    From = MakeBitmap(Width, ROWS, PixelFormat32bppARGB, Source);
    To = MakeBitmap(TargetWidth, ROWS, PixelFormat32bppPARGB, Target);
    Graphics = MakeGraphics(To, Mode, Offset, CompositingModeSourceCopy);
    ok_(__FILE__, Line)(Draw(Graphics, From, 0, 0, TargetWidth, ROWS, SourceX, 0, SourceWidth, ROWS, Wrap) == Ok, "Draw failed\n");
    GdipDeleteGraphics(Graphics);
    for (i = 0; i < TargetWidth; i++)
    {
        ARGB Pixel = Target[4 * TargetWidth + i], Alpha = Alphas ? Alphas[i] : 255;
        ARGB Expected = Alpha << 24 | Values[i] * 0x010101;

        ok_(__FILE__, Line)(IsNear(Pixel, Expected, 2), "Mode %d, pixel %d: got %08lx, expected %08lx\n", Mode, i, Pixel, Expected);
    }
    GdipDisposeImage((GpImage *)From);
    GdipDisposeImage((GpImage *)To);
}

static void Test_Modes(void)
{
    static const BYTE None[6] = { 0 }, Average[6] = { 0, 0, 64 }, Wide[6] = { 0, 0, 40, 24 }, Sharp[6] = { 0, 0, 49, 30 };
    static const BYTE BilinearUp[24] = { 0, 0, 0, 0, 0, 0, 32, 96, 159, 223, 223, 159, 96, 32 };
    static const BYTE BilinearUpNoOffset[24] = { 0, 0, 0, 0, 0, 64, 128, 191, 255, 191, 128, 64 };
    static const BYTE BicubicUp[24] = { 0, 0, 0, 0, 0, 0, 23, 99, 185, 245, 245, 185, 99, 23 };
    static const BYTE SharpUp[24] = { 0, 0, 0, 0, 0, 3, 50, 114, 177, 215, 216, 179, 117, 52, 4 };
    const PixelOffsetMode Half = PixelOffsetModeHighQuality;
    const WrapMode Flip = WrapModeTileFlipXY;
    BYTE Alphas[24];

    CheckRow(__LINE__, Impulse, 24, 0, 24, 6, InterpolationModeDefault, Half, Flip, None, NULL);
    CheckRow(__LINE__, Impulse, 24, 0, 24, 6, InterpolationModeLowQuality, Half, Flip, None, NULL);
    CheckRow(__LINE__, Impulse, 24, 0, 24, 6, InterpolationModeBilinear, Half, Flip, None, NULL);
    CheckRow(__LINE__, Impulse, 24, 0, 24, 6, InterpolationModeBicubic, Half, Flip, None, NULL);
    CheckRow(__LINE__, Impulse, 24, 0, 24, 6, InterpolationModeHighQualityBilinear, Half, Flip, HasSse2 ? Wide : Average, NULL);
    CheckRow(__LINE__, Impulse, 24, 0, 24, 6, InterpolationModeHighQualityBicubic, Half, Flip, HasSse2 ? Sharp : Average, NULL);
    CheckRow(__LINE__, Impulse, 24, 0, 24, 6, InterpolationModeHighQuality, Half, Flip, HasSse2 ? Sharp : Average, NULL);
    CheckRow(__LINE__, Up, 6, 0, 6, 24, InterpolationModeDefault, Half, Flip, BilinearUp, NULL);
    CheckRow(__LINE__, Up, 6, 0, 6, 24, InterpolationModeBilinear, Half, Flip, BilinearUp, NULL);
    CheckRow(__LINE__, Up, 6, 0, 6, 24, InterpolationModeHighQualityBicubic, Half, Flip, HasSse2 ? SharpUp : BilinearUp, NULL);

    memset(Alphas, 255, sizeof(Alphas));
    Alphas[0] = Alphas[23] = 159;
    Alphas[1] = Alphas[22] = 223;
    CheckRow(__LINE__, Up, 6, 0, 6, 24, InterpolationModeBilinear, Half, WrapModeClamp, BilinearUp, Alphas);
    if (HasSse2)
    {
        Alphas[0] = Alphas[23] = 166;
        Alphas[1] = Alphas[22] = 233;
    }
    CheckRow(__LINE__, Up, 6, 0, 6, 24, InterpolationModeBicubic, Half, WrapModeClamp, HasSse2 ? BicubicUp : BilinearUp, Alphas);
    memset(Alphas, 255, sizeof(Alphas));
    Alphas[21] = 191;
    Alphas[22] = 128;
    Alphas[23] = 64;
    CheckRow(__LINE__, Up, 6, 0, 6, 24, InterpolationModeBilinear, PixelOffsetModeNone, WrapModeClamp, BilinearUpNoOffset, Alphas);
}

static void Test_SourceEdge(void)
{
    static const BYTE Row[16] = { 255, 255, 255, 255, 0, 0, 0, 0, 0, 0, 0, 0, 255, 255, 255, 255 };
    static const BYTE Inside[4] = { 0 }, Edges[4] = { 32, 0, 0, 32 };

    CheckRow(__LINE__, Row, 16, 4, 8, 4, InterpolationModeBilinear, PixelOffsetModeHighQuality, WrapModeTileFlipXY, Inside, NULL);
    CheckRow(__LINE__, Row, 16, 4, 8, 4, InterpolationModeHighQualityBilinear, PixelOffsetModeHighQuality,
             WrapModeTileFlipXY, HasSse2 ? Edges : Inside, NULL);
}

static void FillNoise(ARGB *Bits, INT Count)
{
    UINT Seed = 1;
    INT i;

    for (i = 0; i < Count; i++)
    {
        Seed = Seed * 1103515245 + 12345;
        Bits[i] = 0xFF000000 | (Seed >> 8);
    }
}

static void Test_Clip(void)
{
    static ARGB Source[90 * 200], Full[60 * 150], Part[60 * 150];
    const ARGB Untouched = 0xFF123456;
    GpBitmap *From, *To;
    GpGraphics *Graphics;
    INT i, Pass, Wrong;

    FillNoise(Source, _countof(Source));
    From = MakeBitmap(90, 200, PixelFormat32bppARGB, Source);
    To = MakeBitmap(60, 150, PixelFormat32bppPARGB, Full);
    Graphics = MakeGraphics(To, InterpolationModeHighQualityBicubic, PixelOffsetModeHighQuality, CompositingModeSourceOver);
    ok_int(Draw(Graphics, From, 0, 0, 60, 150, 0, 0, 90, 200, WrapModeTileFlipXY), Ok);
    GdipDeleteGraphics(Graphics);
    GdipDisposeImage((GpImage *)To);

    for (Pass = 0; Pass < 3; Pass++)
    {
        INT Shift = Pass == 0 ? 6 : 0;

        for (i = 0; i < _countof(Part); i++)
            Part[i] = Untouched;
        To = MakeBitmap(60, 150, PixelFormat32bppPARGB, Part);
        Graphics = MakeGraphics(To, InterpolationModeHighQualityBicubic, PixelOffsetModeHighQuality,
                                Pass == 2 ? CompositingModeSourceCopy : CompositingModeSourceOver);
        if (Pass)
        {
            ok_int(GdipSetClipRectI(Graphics, 5, 7, 20, 100, CombineModeReplace), Ok);
            ok_int(GdipSetClipRectI(Graphics, 40, 90, 10, 30, CombineModeUnion), Ok);
        }
        ok_int(Draw(Graphics, From, -Shift, -Shift, 60, 150, 0, 0, 90, 200, WrapModeTileFlipXY), Ok);
        GdipDeleteGraphics(Graphics);
        GdipDisposeImage((GpImage *)To);
        for (i = Wrong = 0; i < _countof(Part); i++)
        {
            INT X = i % 60, Y = i / 60;
            BOOL Drawn = Pass == 0 ? X < 54 && Y < 144 :
                         (X >= 5 && X < 25 && Y >= 7 && Y < 107) || (X >= 40 && X < 50 && Y >= 90 && Y < 120);
            ARGB Expected = Drawn ? Full[(Y + Shift) * 60 + X + Shift] : Untouched;

            if (!IsNear(Part[i], Expected, Drawn ? 1 : 0))
                Wrong++;
        }
        ok(Wrong == 0, "Pass %d: %d wrong pixels\n", Pass, Wrong);
    }
    GdipDisposeImage((GpImage *)From);
}

static void Test_Compositing(void)
{
    static const struct
    {
        CompositingMode Mode;
        PixelFormat Format;
        ARGB Expected;
    } Cases[] =
    {
        { CompositingModeSourceOver, PixelFormat32bppPARGB, 0xFFFF8080 },
        { CompositingModeSourceCopy, PixelFormat32bppPARGB, 0x80808080 },
        { CompositingModeSourceOver, PixelFormat32bppRGB, 0x00FF8080 },
        { CompositingModeSourceCopy, PixelFormat32bppRGB, 0x00808080 },
        { CompositingModeSourceOver, 0, 0x00FF8080 },
        { CompositingModeSourceCopy, 0, 0x00808080 },
    };
    ARGB Source[10 * 10], Target[20 * 100], *Bits;
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 20, -100, 1, 32, BI_RGB } };
    GpBitmap *From, *To;
    GpGraphics *Graphics;
    HBITMAP Dib;
    HGDIOBJ Old;
    INT Case, i, Wrong;
    HDC Dc;

    for (i = 0; i < _countof(Source); i++)
        Source[i] = 0x80FFFFFF;
    From = MakeBitmap(10, 10, PixelFormat32bppARGB, Source);
    for (Case = 0; Case < _countof(Cases); Case++)
    {
        To = NULL;
        Dc = NULL;
        Dib = NULL;
        Old = NULL;
        Bits = Target;
        if (Cases[Case].Format)
        {
            for (i = 0; i < 20 * 100; i++)
                Target[i] = 0xFFFF0000;
            To = MakeBitmap(20, 100, Cases[Case].Format, Target);
            Graphics = MakeGraphics(To, InterpolationModeHighQualityBicubic, PixelOffsetModeHighQuality, Cases[Case].Mode);
        }
        else
        {
            Dc = CreateCompatibleDC(NULL);
            Dib = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
            Old = SelectObject(Dc, Dib);
            for (i = 0; i < 20 * 100; i++)
                Bits[i] = 0xFFFF0000;
            ok_int(GdipCreateFromHDC(Dc, &Graphics), Ok);
            GdipSetInterpolationMode(Graphics, InterpolationModeHighQualityBicubic);
            GdipSetPixelOffsetMode(Graphics, PixelOffsetModeHighQuality);
            GdipSetCompositingMode(Graphics, Cases[Case].Mode);
        }
        ok_int(Draw(Graphics, From, 0, 5, 20, 90, 0, 0, 10, 10, WrapModeTileFlipXY), Ok);
        GdipDeleteGraphics(Graphics);
        GdiFlush();
        for (i = Wrong = 0; i < 20 * 100; i++)
        {
            BOOL Inside = i / 20 >= 5 && i / 20 < 95;
            ARGB Mask = Cases[Case].Format == PixelFormat32bppPARGB ? 0xFFFFFFFF : 0x00FFFFFF;

            if (!IsNear(Bits[i] & Mask, (Inside ? Cases[Case].Expected : 0xFFFF0000) & Mask, 1))
                Wrong++;
        }
        ok(Wrong == 0, "Case %d: %d wrong pixels, %08lx in the middle\n", Case, Wrong, Bits[50 * 20 + 10]);
        if (To)
            GdipDisposeImage((GpImage *)To);
        if (Dc)
        {
            SelectObject(Dc, Old);
            DeleteObject(Dib);
            DeleteDC(Dc);
        }
    }
    GdipDisposeImage((GpImage *)From);
}

static void Test_OldPath(void)
{
    static const ARGB Colors[4] = { 0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFFFFFFFF };
    static const BYTE Orders[5][4] = { { 2, 0, 3, 1 }, { 1, 0, 3, 2 }, { 0, 1, 0, 1 }, { 0, 1, 2, 3 }, { 0, 1, 2, 3 } };
    static const ColorMatrix Swap = { { { 0, 0, 1 }, { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, 0, 1 }, { 0, 0, 0, 0, 1 } } };
    ARGB Source[16 * 16], Target[32 * 32], Expected, Pixel;
    GpImageAttributes *Attributes;
    GpBitmap *From, *To;
    GpGraphics *Graphics;
    GpPointF Points[3];
    INT Case, i;

    for (i = 0; i < _countof(Source); i++)
        Source[i] = Colors[(i / 16 >= 8) * 2 + (i % 16 >= 8)];
    From = MakeBitmap(16, 16, PixelFormat32bppARGB, Source);
    for (Case = 0; Case < 5; Case++)
    {
        memset(Target, 0, sizeof(Target));
        To = MakeBitmap(32, 32, PixelFormat32bppPARGB, Target);
        Graphics = MakeGraphics(To, InterpolationModeBilinear, PixelOffsetModeHighQuality, CompositingModeSourceOver);
        Attributes = MakeAttributes(Case == 2 ? WrapModeTile : WrapModeTileFlipXY);
        Points[0].X = Case <= 1 ? 32 : 0;
        Points[0].Y = 0;
        Points[1].X = Case == 0 ? 32 : Case == 1 ? 0 : 32;
        Points[1].Y = Case == 0 ? 32 : 0;
        Points[2].X = Case == 1 ? 32 : 0;
        Points[2].Y = Case == 0 ? 0 : 32;
        if (Case == 3)
            ok_int(GdipSetImageAttributesColorMatrix(Attributes, ColorAdjustTypeBitmap, TRUE, &Swap, NULL, ColorMatrixFlagsDefault), Ok);
        if (Case == 4)
            ok_int(GdipSetImageAttributesGamma(Attributes, ColorAdjustTypeBitmap, TRUE, 2.0f), Ok);
        ok_int(GdipDrawImagePointsRect(Graphics, (GpImage *)From, Points, 3, 0, 0, 16, Case == 2 ? 32 : 16, UnitPixel,
                                       Attributes, NULL, NULL), Ok);
        GdipDisposeImageAttributes(Attributes);
        GdipDeleteGraphics(Graphics);
        for (i = 0; i < 4; i++)
        {
            Pixel = Target[(i / 2 ? 28 : 3) * 32 + (i % 2 ? 24 : 8)];
            Expected = Colors[Orders[Case][i]];
            if (Case == 2 && i >= 2)
                Expected = Colors[i];
            if (Case == 3)
                Expected = (Expected & 0xFF00FF00) | (Expected & 0xFF) << 16 | ((Expected >> 16) & 0xFF);
            ok(IsNear(Pixel, Expected, 1), "Case %d, quarter %d: got %08lx, expected %08lx\n", Case, i, Pixel, Expected);
        }
        GdipDisposeImage((GpImage *)To);
    }
    GdipDisposeImage((GpImage *)From);
}

static void Test_Self(void)
{
    static ARGB Bits[64 * 300], Copy[64 * 300], Expected[64 * 300];
    GpBitmap *Bitmap, *From, *To;
    GpGraphics *Graphics;
    INT i, Wrong;

    for (i = 0; i < _countof(Bits); i++)
        Bits[i] = GREY((i / 64) * 255 / 299);
    memcpy(Copy, Bits, sizeof(Bits));
    memcpy(Expected, Bits, sizeof(Bits));

    From = MakeBitmap(64, 300, PixelFormat32bppARGB, Copy);
    To = MakeBitmap(64, 300, PixelFormat32bppARGB, Expected);
    Graphics = MakeGraphics(To, InterpolationModeBilinear, PixelOffsetModeHighQuality, CompositingModeSourceOver);
    ok_int(Draw(Graphics, From, 0, 100, 32, 200, 0, 0, 64, 200, WrapModeTileFlipXY), Ok);
    GdipDeleteGraphics(Graphics);

    Bitmap = MakeBitmap(64, 300, PixelFormat32bppARGB, Bits);
    Graphics = MakeGraphics(Bitmap, InterpolationModeBilinear, PixelOffsetModeHighQuality, CompositingModeSourceOver);
    ok_int(Draw(Graphics, Bitmap, 0, 0, 32, 150, 0, 0, 64, 300, WrapModeTileFlipXY), Ok);
    memcpy(Bits, Copy, sizeof(Bits));
    ok_int(Draw(Graphics, Bitmap, 0, 100, 32, 200, 0, 0, 64, 200, WrapModeTileFlipXY), Ok);
    GdipDeleteGraphics(Graphics);
    for (i = Wrong = 0; i < _countof(Bits); i++)
        if (!IsNear(Bits[i], Expected[i], 2))
            Wrong++;
    ok(Wrong == 0, "%d wrong pixels\n", Wrong);
    GdipDisposeImage((GpImage *)Bitmap);
    GdipDisposeImage((GpImage *)From);
    GdipDisposeImage((GpImage *)To);
}

static void Test_SharedMemory(void)
{
    static ARGB Bits[64 * 300], Copy[64 * 300], Expected[64 * 300];
    GpBitmap *From, *To;
    GpGraphics *Graphics;
    INT i, Wrong;

    for (i = 0; i < _countof(Bits); i++)
        Bits[i] = GREY((i / 64) * 255 / 299);
    memcpy(Copy, Bits, sizeof(Bits));
    memcpy(Expected, Bits, sizeof(Bits));

    From = MakeBitmap(64, 300, PixelFormat32bppARGB, Copy);
    To = MakeBitmap(64, 300, PixelFormat32bppARGB, Expected);
    Graphics = MakeGraphics(To, InterpolationModeBilinear, PixelOffsetModeHighQuality, CompositingModeSourceOver);
    ok_int(Draw(Graphics, From, 0, 100, 32, 200, 0, 0, 64, 200, WrapModeTileFlipXY), Ok);
    GdipDeleteGraphics(Graphics);
    GdipDisposeImage((GpImage *)From);
    GdipDisposeImage((GpImage *)To);

    From = MakeBitmap(64, 300, PixelFormat32bppARGB, Bits);
    To = MakeBitmap(64, 300, PixelFormat32bppARGB, Bits);
    Graphics = MakeGraphics(To, InterpolationModeBilinear, PixelOffsetModeHighQuality, CompositingModeSourceOver);
    ok_int(Draw(Graphics, From, 0, 100, 32, 200, 0, 0, 64, 200, WrapModeTileFlipXY), Ok);
    GdipDeleteGraphics(Graphics);
    for (i = Wrong = 0; i < _countof(Bits); i++)
        if (!IsNear(Bits[i], Expected[i], 2))
            Wrong++;
    ok(Wrong == 0, "%d wrong pixels\n", Wrong);
    GdipDisposeImage((GpImage *)From);
    GdipDisposeImage((GpImage *)To);
}

static void Test_SharedDib(void)
{
    static const BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 64, -300, 1, 24, BI_RGB } };
    static BYTE Expected[300 * 192];
    HDC Dc = CreateCompatibleDC(NULL);
    BYTE *Bits = NULL, *Copy;
    HBITMAP Dib = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    HGDIOBJ Old;
    GpBitmap *From = NULL;
    GpGraphics *Graphics = NULL;
    INT Pass, i, Wrong;

    ok(Dib != NULL, "CreateDIBSection failed\n");
    if (!Dib)
    {
        DeleteDC(Dc);
        return;
    }
    Old = SelectObject(Dc, Dib);
    Copy = HeapAlloc(GetProcessHeap(), 0, sizeof(Expected));
    for (Pass = 0; Pass < 2; Pass++)
    {
        for (i = 0; i < sizeof(Expected); i++)
            Copy[i] = Bits[i] = i / 192 * 255 / 299;
        ok_int(GdipCreateBitmapFromScan0(64, 300, 192, PixelFormat24bppRGB, Pass ? Bits : Copy, &From), Ok);
        ok_int(GdipCreateFromHDC(Dc, &Graphics), Ok);
        GdipSetInterpolationMode(Graphics, InterpolationModeBilinear);
        GdipSetPixelOffsetMode(Graphics, PixelOffsetModeHighQuality);
        ok_int(Draw(Graphics, From, 0, 100, 32, 200, 0, 0, 64, 200, WrapModeTileFlipXY), Ok);
        GdipDeleteGraphics(Graphics);
        GdipDisposeImage((GpImage *)From);
        GdiFlush();
        if (!Pass)
            memcpy(Expected, Bits, sizeof(Expected));
    }
    for (i = Wrong = 0; i < sizeof(Expected); i++)
        if (abs(Bits[i] - Expected[i]) > 2)
            Wrong++;
    ok(Wrong == 0, "%d wrong bytes\n", Wrong);
    ok(Expected[250 * 192] != 250 * 255 / 299, "Nothing was drawn\n");
    HeapFree(GetProcessHeap(), 0, Copy);
    SelectObject(Dc, Old);
    DeleteObject(Dib);
    DeleteDC(Dc);
}

static void Test_Unscaled(void)
{
    static const BYTE Shifted[24] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255 };

    CheckRow(__LINE__, Impulse, 24, -2, 24, 24, InterpolationModeHighQualityBicubic, PixelOffsetModeHighQuality, WrapModeTileFlipXY, Shifted, NULL);
    CheckRow(__LINE__, Impulse, 24, -2, 24, 24, InterpolationModeHighQualityBilinear, PixelOffsetModeHighQuality, WrapModeTileFlipXY, Shifted, NULL);
    CheckRow(__LINE__, Impulse, 24, -2, 24, 24, InterpolationModeBicubic, PixelOffsetModeHighQuality, WrapModeTileFlipXY, Shifted, NULL);
    CheckRow(__LINE__, Impulse, 24, -2, 24, 24, InterpolationModeBilinear, PixelOffsetModeNone, WrapModeTileFlipXY, Shifted, NULL);
}

static void Test_LowDepth(void)
{
    static const PixelFormat Formats[2] = { PixelFormat1bppIndexed, PixelFormat4bppIndexed };
    static ARGB Source[61 * 90], Read[61 * 90], Shown[2][100 * 100];
    static BYTE Bits[90 * 32];
    BYTE Storage[sizeof(ColorPalette) + 15 * sizeof(ARGB)];
    ColorPalette *Palette = (ColorPalette *)Storage;
    GpBitmap *From, *To;
    GpGraphics *Graphics;
    BitmapData Data;
    GpRect Area;
    INT Depth, Left, Case, Bit, i, Wrong;

    for (Depth = 0; Depth < 2; Depth++)
    {
        Bit = Depth ? 4 : 1;
        Palette->Flags = 0;
        Palette->Count = 1 << Bit;
        for (i = 0; i < (INT)Palette->Count; i++)
            Palette->Entries[i] = 0xFF000000 | (i * 0x0E1B27 + 0x102030);
        memset(Bits, 0, sizeof(Bits));
        for (i = 0; i < _countof(Source); i++)
        {
            INT x = i % 61, y = i / 61, Index = ((x * 7 + y * 5) / 11 + x / 9) & ((1 << Bit) - 1);

            Bits[y * 32 + x * Bit / 8] |= Index << (8 - Bit - x * Bit % 8);
            Source[i] = Palette->Entries[Index];
        }
        From = NULL;
        ok_int(GdipCreateBitmapFromScan0(61, 90, 32, Formats[Depth], Bits, &From), Ok);
        ok_int(GdipSetImagePalette((GpImage *)From, Palette), Ok);

        for (Left = 0; Left < 9; Left++)
        {
            Area.X = Left;
            Area.Y = 2;
            Area.Width = 61 - Left;
            Area.Height = 80;
            memset(&Data, 0, sizeof(Data));
            ok_int(GdipBitmapLockBits(From, &Area, ImageLockModeRead, PixelFormat32bppARGB, &Data), Ok);
            for (i = Wrong = 0; i < Area.Width * Area.Height; i++)
                Wrong += ((ARGB *)((BYTE *)Data.Scan0 + i / Area.Width * Data.Stride))[i % Area.Width] !=
                         Source[(i / Area.Width + 2) * 61 + i % Area.Width + Left];
            ok(!Wrong, "Depth %d, left %d: %d pixels are wrong\n", Bit, Left, Wrong);
            GdipBitmapUnlockBits(From, &Data);

            memset(Read, 0x55, sizeof(Read));
            Data.Width = Area.Width;
            Data.Height = Area.Height;
            Data.Stride = 61 * sizeof(ARGB);
            Data.PixelFormat = PixelFormat32bppARGB;
            Data.Scan0 = Read;
            Data.Reserved = 0;
            ok_int(GdipBitmapLockBits(From, &Area, ImageLockModeRead | ImageLockModeUserInputBuf, PixelFormat32bppARGB, &Data), Ok);
            for (i = Wrong = 0; i < _countof(Read); i++)
                Wrong += Read[i] != (i / 61 < Area.Height && i % 61 < Area.Width ? Source[i + 2 * 61 + Left] : 0x55555555);
            ok(!Wrong, "Depth %d, left %d: %d pixels in the caller's buffer are wrong\n", Bit, Left, Wrong);
            GdipBitmapUnlockBits(From, &Data);
        }

        for (Case = 0; Case < 3; Case++)
        {
            GpBitmap *Pictures[2] = { From, MakeBitmap(61, 90, PixelFormat32bppARGB, Source) };
            INT Size = Case ? 100 : 20;

            for (i = 0; i < 2; i++)
            {
                memset(Shown[i], 0, sizeof(Shown[i]));
                To = MakeBitmap(100, 100, PixelFormat32bppPARGB, Shown[i]);
                Graphics = MakeGraphics(To, InterpolationModeHighQualityBicubic, PixelOffsetModeHighQuality, CompositingModeSourceCopy);
                ok_int(Draw(Graphics, Pictures[i], 0, 0, Size, Size, Case == 2 ? 13 : 0, 3, 45, 80, WrapModeTileFlipXY), Ok);
                GdipDeleteGraphics(Graphics);
                GdipDisposeImage((GpImage *)To);
            }
            for (i = Wrong = 0; i < _countof(Shown[0]); i++)
                Wrong += !IsNear(Shown[0][i], Shown[1][i], 1);
            ok(!Wrong, "Depth %d, case %d: %d pixels differ from the 32 bit picture\n", Bit, Case, Wrong);
            GdipDisposeImage((GpImage *)Pictures[1]);
        }
        GdipDisposeImage((GpImage *)From);
    }
}

static void Test_Large(void)
{
    static const INT Sizes[][4] = { { 4000, 16, 16, 16 }, { 5, 5, 4000, 5 }, { 1, 1, 300, 300 }, { 300, 300, 1, 1 } };
    INT Case, i, Wrong;

    for (Case = 0; Case < _countof(Sizes); Case++)
    {
        INT Width = Sizes[Case][0], Height = Sizes[Case][1], ToWidth = Sizes[Case][2], ToHeight = Sizes[Case][3];
        ARGB *Source = HeapAlloc(GetProcessHeap(), 0, Width * Height * 4);
        ARGB *Target = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, ToWidth * ToHeight * 4);
        GpBitmap *From, *To;
        GpGraphics *Graphics;

        for (i = 0; i < Width * Height; i++)
            Source[i] = 0xFF4080C0;
        From = MakeBitmap(Width, Height, PixelFormat32bppARGB, Source);
        To = MakeBitmap(ToWidth, ToHeight, PixelFormat32bppPARGB, Target);
        Graphics = MakeGraphics(To, InterpolationModeHighQualityBicubic, PixelOffsetModeHighQuality, CompositingModeSourceOver);
        ok_int(Draw(Graphics, From, 0, 0, ToWidth, ToHeight, 0, 0, Width, Height, WrapModeTileFlipXY), Ok);
        for (i = Wrong = 0; i < ToWidth * ToHeight; i++)
            if (!IsNear(Target[i], 0xFF4080C0, 3))
                Wrong++;
        ok(Wrong == 0, "Case %d: %d wrong pixels, first %08lx\n", Case, Wrong, Target[0]);
        GdipDeleteGraphics(Graphics);
        GdipDisposeImage((GpImage *)From);
        GdipDisposeImage((GpImage *)To);
        HeapFree(GetProcessHeap(), 0, Source);
        HeapFree(GetProcessHeap(), 0, Target);
    }
}

START_TEST(ScalePixels)
{
    struct GdiplusStartupInput Input = { 1 };
    ULONG_PTR Token;

    HasSse2 = IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE);
    trace("SSE2: %d\n", HasSse2);
    ok_int(GdiplusStartup(&Token, &Input, NULL), Ok);
    Test_Modes();
    Test_SourceEdge();
    Test_Clip();
    Test_Compositing();
    Test_OldPath();
    Test_Self();
    Test_SharedMemory();
    Test_SharedDib();
    Test_Unscaled();
    Test_LowDepth();
    Test_Large();
    GdiplusShutdown(Token);
}
