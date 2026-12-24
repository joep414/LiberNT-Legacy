/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the coverage of antialiased fills and that every kind of target gets the same pixels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>

#define WIDTH 48
#define HEIGHT 40
#define SAMPLES 8
#define BACKGROUND 0xFFE0E8F0
#define ROUNDING 3

typedef void (*DRAW)(GpGraphics *Graphics);

static UINT Seed;

static INT Random(INT Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 16) % Limit;
}

static void FillPolygon(GpGraphics *Graphics, ARGB Color, const GpPointF *Points, INT Count, GpFillMode Mode)
{
    GpSolidFill *Brush = NULL;
    GpStatus Status;

    GdipCreateSolidFill(Color, &Brush);
    Status = GdipFillPolygon(Graphics, (GpBrush *)Brush, Points, Count, Mode);
    ok(Status == Ok, "GdipFillPolygon returned %d\n", Status);
    GdipDeleteBrush((GpBrush *)Brush);
}

static UINT SampledCoverage(const GpPointF *Points, INT Count, GpFillMode Mode, INT PixelX, INT PixelY)
{
    INT Row, Column, i, Winding;
    UINT Inside = 0;

    for (Row = 0; Row < SAMPLES; Row++)
    {
        for (Column = 0; Column < SAMPLES; Column++)
        {
            REAL X = PixelX + (Column + 0.5f) / SAMPLES, Y = PixelY + (Row + 0.5f) / SAMPLES;

            for (i = Winding = 0; i < Count; i++)
            {
                const GpPointF *From = &Points[i], *To = &Points[(i + 1) % Count];

                if ((From->Y <= Y) != (To->Y <= Y) &&
                    From->X + (Y - From->Y) * (To->X - From->X) / (To->Y - From->Y) < X)
                    Winding += From->Y < To->Y ? 1 : -1;
            }
            Inside += Mode == FillModeWinding ? Winding != 0 : Winding & 1;
        }
    }
    return Inside * 255 / (SAMPLES * SAMPLES);
}

static void TestCoverage(void)
{
    INT Round, i, x, y, Count, Error, Worst, WrongInside;
    GpPointF Points[8];
    GpBitmap *Bitmap;
    GpGraphics *Graphics;
    GpFillMode Mode;
    ARGB Color;

    for (Round = 0; Round < 24; Round++)
    {
        Seed = Round + 1;
        Mode = Round & 1 ? FillModeWinding : FillModeAlternate;
        Count = 3 + Random(6);
        for (i = 0; i < Count; i++)
        {
            Points[i].X = (Random((WIDTH + 16) * 8) - 64) / 8.0f;
            Points[i].Y = (Random((HEIGHT + 16) * 4) - 32) / 4.0f;
        }

        Bitmap = NULL;
        Graphics = NULL;
        GdipCreateBitmapFromScan0(WIDTH, HEIGHT, 0, PixelFormat32bppARGB, NULL, &Bitmap);
        GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
        GdipSetSmoothingMode(Graphics, SmoothingModeAntiAlias);
        GdipSetPixelOffsetMode(Graphics, PixelOffsetModeHalf);
        FillPolygon(Graphics, 0xFF000000, Points, Count, Mode);

        for (y = Worst = WrongInside = 0; y < HEIGHT; y++)
        {
            for (x = 0; x < WIDTH; x++)
            {
                UINT Expected = SampledCoverage(Points, Count, Mode, x, y);

                Color = 0;
                GdipBitmapGetPixel(Bitmap, x, y, &Color);
                Error = abs((INT)(Color >> 24) - (INT)Expected);
                Worst = max(Worst, Error);
                WrongInside += Error > 128;
            }
        }
        ok(!WrongInside, "polygon %d, mode %d: %d pixels are on the wrong side\n", Round, Mode, WrongInside);
        ok(Worst <= 80, "polygon %d, mode %d: the coverage is off by up to %d of 255\n", Round, Mode, Worst);

        GdipDeleteGraphics(Graphics);
        GdipDisposeImage((GpImage *)Bitmap);
    }
}

static void DrawShapes(GpGraphics *Graphics)
{
    static const GpPointF Star[] = { { 24, 3 }, { 36, 37 }, { 3, 15 }, { 45, 15 }, { 12, 37 } };
    GpSolidFill *Brush = NULL;

    FillPolygon(Graphics, 0xFF3060C0, Star, ARRAYSIZE(Star), FillModeWinding);
    GdipCreateSolidFill(0x80C03020, &Brush);
    GdipFillEllipseI(Graphics, (GpBrush *)Brush, -6, 8, 40, 20);
    GdipDeleteBrush((GpBrush *)Brush);
}

static void DrawRectangle(GpGraphics *Graphics)
{
    GpSolidFill *Brush = NULL;

    GdipSetPixelOffsetMode(Graphics, PixelOffsetModeHalf);
    GdipCreateSolidFill(0xFF205080, &Brush);
    GdipFillRectangleI(Graphics, (GpBrush *)Brush, -5, 6, 30, 50);
    GdipFillRectangle(Graphics, (GpBrush *)Brush, 28.5f, 4.25f, 10.0f, 20.5f);
    GdipDeleteBrush((GpBrush *)Brush);
}

static void DrawGradient(GpGraphics *Graphics)
{
    GpRect Rect = { 0, 0, WIDTH, HEIGHT };
    GpLineGradient *Brush = NULL;

    GdipCreateLineBrushFromRectI(&Rect, 0xFF204080, 0x80F0C040, LinearGradientModeVertical, WrapModeTile, &Brush);
    GdipFillEllipseI(Graphics, (GpBrush *)Brush, 4, 4, 38, 30);
    GdipDeleteBrush((GpBrush *)Brush);
}

static void DrawClipped(GpGraphics *Graphics)
{
    GdipSetClipRectI(Graphics, 6, 5, 34, 28, CombineModeReplace);
    GdipSetClipRectI(Graphics, 18, 12, 9, 11, CombineModeExclude);
    DrawShapes(Graphics);
    DrawRectangle(Graphics);
}

static void DrawTransformed(GpGraphics *Graphics)
{
    GdipTranslateWorldTransform(Graphics, 20, -4, MatrixOrderPrepend);
    GdipRotateWorldTransform(Graphics, 30, MatrixOrderPrepend);
    DrawShapes(Graphics);
}

static void DrawPen(GpGraphics *Graphics)
{
    GpPen *Pen = NULL;

    GdipCreatePen1(0xFFD02020, 3.0f, UnitPixel, &Pen);
    GdipDrawEllipseI(Graphics, Pen, 4, 4, 38, 30);
    GdipDrawLineI(Graphics, Pen, -10, 30, 60, 12);
    GdipDeletePen(Pen);
}

static const struct
{
    const char *Name;
    DRAW Draw;
} Drawings[] =
{
    { "shapes", DrawShapes },
    { "rectangles", DrawRectangle },
    { "gradient", DrawGradient },
    { "clipped shapes", DrawClipped },
    { "transformed shapes", DrawTransformed },
    { "pen", DrawPen },
};

static void Draw(GpGraphics *Graphics, DRAW Function)
{
    GdipGraphicsClear(Graphics, BACKGROUND);
    GdipSetSmoothingMode(Graphics, SmoothingModeAntiAlias);
    Function(Graphics);
}

static void DrawReference(DRAW Function, ARGB *Pixels)
{
    GpBitmap *Bitmap = NULL;
    GpGraphics *Graphics = NULL;
    INT x, y;

    GdipCreateBitmapFromScan0(WIDTH, HEIGHT, 0, PixelFormat32bppARGB, NULL, &Bitmap);
    GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
    Draw(Graphics, Function);
    GdipDeleteGraphics(Graphics);
    for (y = 0; y < HEIGHT; y++)
        for (x = 0; x < WIDTH; x++)
            GdipBitmapGetPixel(Bitmap, x, y, &Pixels[y * WIDTH + x]);
    GdipDisposeImage((GpImage *)Bitmap);
}

static void TestTarget(const char *Target, INT DibHeight, WORD BitCount)
{
    static ARGB Reference[WIDTH * HEIGHT];
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, DibHeight, 1, BitCount, BI_RGB } };
    HBITMAP Bitmap, OldBitmap;
    GpGraphics *Graphics;
    HDC ScreenDC, DC;
    PVOID Bits;
    INT i, x, y, Channel, Wrong;

    for (i = 0; i < (INT)ARRAYSIZE(Drawings); i++)
    {
        DrawReference(Drawings[i].Draw, Reference);

        ScreenDC = GetDC(NULL);
        DC = CreateCompatibleDC(ScreenDC);
        if (BitCount)
            Bitmap = CreateDIBSection(DC, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
        else
            Bitmap = CreateCompatibleBitmap(ScreenDC, WIDTH, HEIGHT);
        ReleaseDC(NULL, ScreenDC);
        ok(Bitmap != NULL, "%s: no bitmap\n", Target);
        OldBitmap = SelectObject(DC, Bitmap);

        Graphics = NULL;
        GdipCreateFromHDC(DC, &Graphics);
        Draw(Graphics, Drawings[i].Draw);
        GdipDeleteGraphics(Graphics);

        for (y = Wrong = 0; y < HEIGHT; y++)
        {
            for (x = 0; x < WIDTH; x++)
            {
                COLORREF Color = GetPixel(DC, x, y);
                ARGB Expected = Reference[y * WIDTH + x];
                INT Got[3] = { GetRValue(Color), GetGValue(Color), GetBValue(Color) };

                for (Channel = 0; Channel < 3; Channel++)
                {
                    if (abs(Got[Channel] - (INT)(Expected >> (16 - Channel * 8) & 0xFF)) > ROUNDING)
                    {
                        Wrong++;
                        break;
                    }
                }
            }
        }
        ok(!Wrong, "%s, %s: %d pixels differ from the ARGB bitmap\n", Target, Drawings[i].Name, Wrong);

        SelectObject(DC, OldBitmap);
        DeleteObject(Bitmap);
        DeleteDC(DC);
    }
}

static void TestMixedWithGdi(void)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    RECT Left = { 0, 0, WIDTH / 2, HEIGHT }, Top = { 0, 0, WIDTH, 10 };
    GpGraphics *Graphics = NULL;
    GpSolidFill *Brush = NULL;
    HBITMAP Bitmap, OldBitmap;
    HDC DC = CreateCompatibleDC(NULL);
    COLORREF Color;
    PVOID Bits;

    Bitmap = CreateDIBSection(DC, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    OldBitmap = SelectObject(DC, Bitmap);
    SetViewportOrgEx(DC, 3, 2, NULL);
    GdipCreateFromHDC(DC, &Graphics);
    GdipSetSmoothingMode(Graphics, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(Graphics, PixelOffsetModeHalf);
    GdipCreateSolidFill(0x80FF0000, &Brush);

    FillRect(DC, &Left, GetStockObject(WHITE_BRUSH));
    GdipFillRectangleI(Graphics, (GpBrush *)Brush, 0, 0, WIDTH, HEIGHT);
    FillRect(DC, &Top, GetStockObject(BLACK_BRUSH));

    Color = GetPixel(DC, 5, 20);
    ok(GetRValue(Color) >= 0xFD && abs(GetGValue(Color) - 0x7F) <= ROUNDING, "over GDI white: 0x%06lx\n", Color);
    Color = GetPixel(DC, WIDTH / 2 + 5, 20);
    ok(abs(GetRValue(Color) - 0x80) <= ROUNDING && GetGValue(Color) == 0, "over black: 0x%06lx\n", Color);
    Color = GetPixel(DC, 5, 5);
    ok(Color == 0, "under a later GDI fill: 0x%06lx\n", Color);
    SetViewportOrgEx(DC, 0, 0, NULL);
    ok(GetPixel(DC, 1, 20) == 0, "left of the origin: 0x%06lx\n", GetPixel(DC, 1, 20));

    GdipDeleteBrush((GpBrush *)Brush);
    GdipDeleteGraphics(Graphics);
    SelectObject(DC, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(DC);
}

START_TEST(AntialiasFill)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR Token;
    GpStatus Status;

    Status = GdiplusStartup(&Token, &Input, NULL);
    ok(Status == Ok, "GdiplusStartup returned %d\n", Status);
    if (Status != Ok)
        return;

    TestCoverage();
    TestTarget("top-down 32 bpp DIB", -HEIGHT, 32);
    TestTarget("bottom-up 32 bpp DIB", HEIGHT, 32);
    TestTarget("24 bpp DIB", HEIGHT, 24);
    TestTarget("compatible bitmap", 0, 0);
    TestMixedWithGdi();

    GdiplusShutdown(Token);
}
