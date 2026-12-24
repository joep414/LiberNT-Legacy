/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the exact pixels and colors of fills with and without antialiasing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <math.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>

#define WIDTH 48
#define HEIGHT 40
#define MAX_POINTS 9
#define MAX_CROSSINGS (MAX_POINTS + 1)

typedef struct
{
    BOOL Antialias;
    BOOL HalfOffset;
    GpFillMode Mode;
    BOOL Rectangle;
} SETTINGS;

typedef struct
{
    LONGLONG X;
    INT Direction;
} CROSSING;

static UINT Seed;
static BYTE Expected[HEIGHT][WIDTH];

static INT Random(INT Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 16) % Limit;
}

static LONGLONG CeilDivide(LONGLONG Numerator, LONGLONG Divisor)
{
    LONGLONG Quotient = Numerator / Divisor;

    return Quotient + (Quotient * Divisor < Numerator);
}

/* A vertex sits on a grid of 1/16 pixel. */
static LONGLONG FixedVertex(REAL Value, const SETTINGS *Settings)
{
    double Position = Value;

    if (Settings->Antialias && !Settings->HalfOffset)
        Position += 0.5;
    if (!Settings->Antialias && Settings->HalfOffset)
        Position -= 0.5;
    if (Settings->Rectangle && !Settings->Antialias)
        return (LONGLONG)floor(Position * 16 + 0.5);
    return CeilDivide((LONGLONG)floor(Position * 256 + 0.5), 16);
}

static void ComputeExpected(const GpPointF *Points, INT Count, const SETTINGS *Settings)
{
    INT ScaleX = Settings->Antialias ? 8 : 1, ScaleY = Settings->Antialias ? 4 : 1;
    static INT Samples[HEIGHT][WIDTH];
    CROSSING Crossings[MAX_CROSSINGS], Swap;
    INT Line, i, j, Found, Winding;
    LONGLONG Left = 0, x;

    memset(Samples, 0, sizeof(Samples));
    for (Line = 0; Line < HEIGHT * ScaleY; Line++)
    {
        LONGLONG Y = Line * 16;

        for (i = Found = 0; i < Count; i++)
        {
            const GpPointF *From = &Points[i], *To = &Points[(i + 1) % Count];
            LONGLONG X0 = FixedVertex(From->X, Settings) * ScaleX, Y0 = FixedVertex(From->Y, Settings) * ScaleY;
            LONGLONG X1 = FixedVertex(To->X, Settings) * ScaleX, Y1 = FixedVertex(To->Y, Settings) * ScaleY;
            INT Direction = Y0 < Y1 ? 1 : -1;

            if (Y0 > Y1)
            {
                x = X0; X0 = X1; X1 = x;
                x = Y0; Y0 = Y1; Y1 = x;
            }
            if (Y < Y0 || Y >= Y1)
                continue;
            Crossings[Found].X = CeilDivide(X0 * (Y1 - Y0) + (Y - Y0) * (X1 - X0), (Y1 - Y0) * 16);
            Crossings[Found].Direction = Direction;
            for (j = Found++; j > 0 && Crossings[j - 1].X > Crossings[j].X; j--)
            {
                Swap = Crossings[j];
                Crossings[j] = Crossings[j - 1];
                Crossings[j - 1] = Swap;
            }
        }
        for (i = Winding = 0; i < Found; i++)
        {
            if (!Winding)
                Left = Crossings[i].X;
            Winding = Settings->Mode == FillModeWinding ? Winding + Crossings[i].Direction : !Winding;
            if (!Winding)
            {
                for (x = max(Left, 0); x < min(Crossings[i].X, WIDTH * ScaleX); x++)
                    Samples[Line / ScaleY][x / ScaleX]++;
            }
        }
    }
    for (i = 0; i < HEIGHT; i++)
        for (j = 0; j < WIDTH; j++)
            Expected[i][j] = (Samples[i][j] * 255 + ScaleX * ScaleY / 2) / (ScaleX * ScaleY);
}

static void Prepare(GpGraphics *Graphics, const SETTINGS *Settings)
{
    GdipSetSmoothingMode(Graphics, Settings->Antialias ? SmoothingModeAntiAlias : SmoothingModeNone);
    GdipSetPixelOffsetMode(Graphics, Settings->HalfOffset ? PixelOffsetModeHalf : PixelOffsetModeDefault);
}

static void FillPoints(GpGraphics *Graphics, const GpPointF *Points, INT Count, const SETTINGS *Settings)
{
    GpSolidFill *Brush = NULL;
    GpStatus Status;

    Prepare(Graphics, Settings);
    GdipCreateSolidFill(0xFF000000, &Brush);
    if (Settings->Rectangle)
        Status = GdipFillRectangle(Graphics, (GpBrush *)Brush, Points[0].X, Points[0].Y,
            Points[2].X - Points[0].X, Points[2].Y - Points[0].Y);
    else
        Status = GdipFillPolygon(Graphics, (GpBrush *)Brush, Points, Count, Settings->Mode);
    ok(Status == Ok, "the fill returned %d\n", Status);
    GdipDeleteBrush((GpBrush *)Brush);
}

static void CheckPoints(const char *Name, INT Round, const GpPointF *Points, INT Count, const SETTINGS *Settings)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 24, BI_RGB } };
    INT x, y, Wrong, Worst;
    GpBitmap *Bitmap = NULL;
    GpGraphics *Graphics = NULL;
    HBITMAP Dib, OldBitmap;
    ARGB Color;
    PVOID Bits;
    HDC DC;

    ComputeExpected(Points, Count, Settings);

    GdipCreateBitmapFromScan0(WIDTH, HEIGHT, 0, PixelFormat32bppARGB, NULL, &Bitmap);
    GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
    FillPoints(Graphics, Points, Count, Settings);
    GdipDeleteGraphics(Graphics);
    for (y = Wrong = Worst = 0; y < HEIGHT; y++)
    {
        for (x = 0; x < WIDTH; x++)
        {
            Color = 0;
            GdipBitmapGetPixel(Bitmap, x, y, &Color);
            Wrong += Color >> 24 != Expected[y][x];
            Worst = max(Worst, abs((INT)(Color >> 24) - Expected[y][x]));
        }
    }
    GdipDisposeImage((GpImage *)Bitmap);
    ok(!Wrong, "%s %d, antialias %d, half offset %d, mode %d: %d pixels of the bitmap are off by up to %d\n",
       Name, Round, Settings->Antialias, Settings->HalfOffset, Settings->Mode, Wrong, Worst);

    DC = CreateCompatibleDC(NULL);
    Dib = CreateDIBSection(DC, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    OldBitmap = SelectObject(DC, Dib);
    PatBlt(DC, 0, 0, WIDTH, HEIGHT, WHITENESS);
    Graphics = NULL;
    GdipCreateFromHDC(DC, &Graphics);
    FillPoints(Graphics, Points, Count, Settings);
    GdipDeleteGraphics(Graphics);
    GdiFlush();
    for (y = Wrong = Worst = 0; y < HEIGHT; y++)
    {
        for (x = 0; x < WIDTH; x++)
        {
            INT Got = 255 - ((BYTE *)Bits)[y * WIDTH * 3 + x * 3];

            Wrong += Got != Expected[y][x];
            Worst = max(Worst, abs(Got - Expected[y][x]));
        }
    }
    SelectObject(DC, OldBitmap);
    DeleteObject(Dib);
    DeleteDC(DC);
    ok(!Wrong, "%s %d, antialias %d, half offset %d, mode %d: %d pixels of the DIB are off by up to %d\n",
       Name, Round, Settings->Antialias, Settings->HalfOffset, Settings->Mode, Wrong, Worst);
}

static void TestPolygons(void)
{
    GpPointF Points[MAX_POINTS];
    INT Round, i, Count;

    for (Round = 0; Round < 32; Round++)
    {
        SETTINGS Settings = { Round & 1, Round >> 1 & 1, Round >> 2 & 1, FALSE };

        Seed = Round + 1;
        Count = 3 + Random(MAX_POINTS - 2);
        for (i = 0; i < Count; i++)
        {
            Points[i].X = (Random((WIDTH + 20) * 100) - 1000) / 100.0f;
            Points[i].Y = (Random((HEIGHT + 20) * 100) - 1000) / 100.0f;
        }
        CheckPoints("polygon", Round, Points, Count, &Settings);
    }
}

static void TestRectangles(void)
{
    INT Round;

    for (Round = 0; Round < 64; Round++)
    {
        SETTINGS Settings = { Round & 1, Round >> 1 & 1, FillModeAlternate, TRUE };
        REAL Left, Top, Right, Bottom;

        Seed = Round + 1;
        Left = (Random(WIDTH * 64) - 256) / 64.0f;
        Top = (Random(HEIGHT * 64) - 256) / 64.0f;
        Right = Left + Random(30 * 64) / 64.0f;
        Bottom = Top + Random(20 * 64) / 64.0f;
        {
            GpPointF Points[4] = { { Left, Top }, { Right, Top }, { Right, Bottom }, { Left, Bottom } };

            CheckPoints("rectangle", Round, Points, 4, &Settings);
        }
    }
}

static const struct
{
    const char *Name;
    INT Beziers;
    BOOL Antialias;
    BOOL HalfOffset;
    REAL Points[8];
    USHORT RowSums[HEIGHT];
} Curves[] =
{
    { "ellipse", 0, TRUE, FALSE, { 4.3f, 4.7f, 38.5f, 29.2f },
        {
            0, 0, 0, 0, 0, 1008, 3698, 5036, 6008, 6821,
            7411, 7969, 8383, 8766, 9084, 9316, 9530, 9658, 9722, 9786,
            9786, 9722, 9658, 9499, 9276, 9084, 8734, 8352, 7913, 7363,
            6726, 5944, 4956, 3570, 864, 0, 0, 0, 0, 0
        } },
    { "ellipse, half offset", 0, TRUE, TRUE, { 4.0f, 4.0f, 38.0f, 30.0f },
        {
            0, 0, 0, 0, 1681, 3936, 5180, 6056, 6806, 7364,
            7874, 8304, 8638, 8949, 9172, 9372, 9522, 9586, 9650, 9666,
            9602, 9538, 9427, 9228, 9020, 8750, 8384, 8000, 7490, 6964,
            6248, 5434, 4288, 2518, 0, 0, 0, 0, 0, 0
        } },
    { "ellipse without antialiasing", 0, FALSE, FALSE, { 4.3f, 4.7f, 38.5f, 29.2f },
        {
            0, 0, 0, 0, 0, 1530, 4080, 5100, 6120, 7140,
            7650, 8160, 8415, 8670, 9180, 9180, 9690, 9690, 9690, 9690,
            9690, 9690, 9690, 9690, 9180, 9180, 8670, 8160, 7650, 7140,
            6630, 5865, 4590, 3570, 0, 0, 0, 0, 0, 0
        } },
    { "ellipse without antialiasing, half offset", 0, FALSE, TRUE, { 4.0f, 4.0f, 38.0f, 30.0f },
        {
            0, 0, 0, 0, 2550, 4080, 5100, 6120, 7140, 7650,
            8160, 8160, 8670, 9180, 9180, 9180, 9690, 9690, 9690, 9690,
            9690, 9690, 9180, 9180, 9180, 8670, 8160, 8160, 7650, 7140,
            6120, 5100, 4080, 2550, 0, 0, 0, 0, 0, 0
        } },
    { "small ellipse", 0, TRUE, FALSE, { 10.2f, 9.9f, 5.5f, 7.25f },
        {
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            160, 893, 1211, 1355, 1371, 1307, 1067, 431, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0
        } },
    { "curve", 1, TRUE, FALSE, { 3.0f, 35.0f, 8.0f, -12.0f, 44.0f, -6.0f, 45.0f, 30.0f },
        {
            0, 0, 1609, 3140, 4048, 4758, 5419, 5881, 6343, 6806,
            7148, 7467, 7778, 8088, 8359, 8583, 8789, 9005, 9204, 9371,
            9531, 9666, 9793, 9913, 10033, 10136, 10216, 10304, 10376, 10432,
            10351, 8662, 6567, 4463, 2368, 392, 0, 0, 0, 0
        } },
    { "curve, half offset", 1, TRUE, TRUE, { 3.3f, 35.1f, 60.2f, 20.7f, -14.6f, 8.4f, 40.9f, 2.2f },
        {
            0, 0, 360, 1817, 2797, 3411, 3698, 3793, 3705, 3490,
            3147, 2781, 2335, 1873, 1379, 869, 390, 144, 550, 996,
            1402, 1745, 2072, 2335, 2550, 2686, 2733, 2765, 2701, 2526,
            2295, 1977, 1578, 1091, 502, 24, 0, 0, 0, 0
        } },
    { "curve without antialiasing", 1, FALSE, FALSE, { 3.0f, 35.0f, 8.0f, -12.0f, 44.0f, -6.0f, 45.0f, 30.0f },
        {
            0, 0, 2040, 3315, 4080, 4845, 5610, 5865, 6375, 6885,
            7140, 7395, 7905, 8160, 8415, 8415, 8925, 8925, 9435, 9435,
            9435, 9690, 9945, 9945, 9945, 10200, 10200, 10200, 10200, 10455,
            10455, 8415, 6375, 4080, 2040, 0, 0, 0, 0, 0
        } },
    { "curve without antialiasing, half offset", 1, FALSE, TRUE, { 3.3f, 35.1f, 60.2f, 20.7f, -14.6f, 8.4f, 40.9f, 2.2f },
        {
            0, 0, 510, 2040, 2805, 3315, 3825, 3825, 3825, 3570,
            3060, 2550, 2295, 1785, 1275, 765, 510, 255, 765, 1020,
            1530, 1785, 2040, 2295, 2805, 2805, 2805, 2805, 2550, 2550,
            2040, 2040, 1530, 1020, 510, 0, 0, 0, 0, 0
        } },
};

static void TestCurves(void)
{
    INT i, x, y, Sum;

    for (i = 0; i < (INT)ARRAYSIZE(Curves); i++)
    {
        SETTINGS Settings = { Curves[i].Antialias, Curves[i].HalfOffset };
        const REAL *Points = Curves[i].Points;
        GpBitmap *Bitmap = NULL;
        GpGraphics *Graphics = NULL;
        GpSolidFill *Brush = NULL;
        GpPath *Path = NULL;
        GpStatus Status;
        ARGB Color;

        GdipCreateBitmapFromScan0(WIDTH, HEIGHT, 0, PixelFormat32bppARGB, NULL, &Bitmap);
        GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
        Prepare(Graphics, &Settings);
        GdipCreateSolidFill(0xFF000000, &Brush);
        if (Curves[i].Beziers)
        {
            GdipCreatePath(FillModeAlternate, &Path);
            GdipAddPathBeziers(Path, (const GpPointF *)Points, 4);
            Status = GdipFillPath(Graphics, (GpBrush *)Brush, Path);
            GdipDeletePath(Path);
        }
        else
            Status = GdipFillEllipse(Graphics, (GpBrush *)Brush, Points[0], Points[1], Points[2], Points[3]);
        ok(Status == Ok, "%s: the fill returned %d\n", Curves[i].Name, Status);
        GdipDeleteBrush((GpBrush *)Brush);
        GdipDeleteGraphics(Graphics);
        for (y = 0; y < HEIGHT; y++)
        {
            for (x = Sum = 0; x < WIDTH; x++)
            {
                Color = 0;
                GdipBitmapGetPixel(Bitmap, x, y, &Color);
                Sum += Color >> 24;
            }
            ok(Sum == Curves[i].RowSums[y], "%s: row %d covers %d, expected %d\n",
               Curves[i].Name, y, Sum, Curves[i].RowSums[y]);
        }
        GdipDisposeImage((GpImage *)Bitmap);
    }
}

static const struct
{
    PixelFormat Format;
    ARGB Background;
} Formats[] =
{
    { PixelFormat32bppARGB, 0xC0E0D0F0 },
    { PixelFormat32bppPARGB, 0xC0E0D0F0 },
    { PixelFormat32bppRGB, 0xFFE0D0F0 },
    { PixelFormat24bppRGB, 0xFFE0D0F0 },
};

static UINT Multiply(UINT Left, UINT Right)
{
    return (Left * Right + 127) / 255;
}

static ARGB Premultiply(ARGB Color)
{
    UINT Alpha = Color >> 24;

    return Alpha << 24 | Multiply(Color >> 16 & 0xFF, Alpha) << 16 |
           Multiply(Color >> 8 & 0xFF, Alpha) << 8 | Multiply(Color & 0xFF, Alpha);
}

static ARGB Unpremultiply(ARGB Color)
{
    UINT Alpha = Color >> 24, Factor;

    if (!Alpha)
        return 0;
    Factor = (255 << 16) / Alpha;
    return Alpha << 24 | ((Color >> 16 & 0xFF) * Factor >> 16) << 16 |
           ((Color >> 8 & 0xFF) * Factor >> 16) << 8 | (Color & 0xFF) * Factor >> 16;
}

static ARGB Blend(ARGB Background, ARGB Color, UINT Coverage, CompositingMode Mode)
{
    ARGB Result = 0;
    INT Shift;

    Background = Premultiply(Background);
    Color = Premultiply(Color);
    for (Shift = 0; Shift < 32; Shift += 8)
        Result |= ((Color >> Shift & 0xFF) * Coverage + 16) / 32 << Shift;
    Color = Result;
    if (Mode == CompositingModeSourceCopy)
        return Color;
    for (Shift = 0, Result = 0; Shift < 32; Shift += 8)
        Result |= ((Color >> Shift & 0xFF) + Multiply(Background >> Shift & 0xFF, 255 - (Color >> 24))) << Shift;
    return Result;
}

static void TestBlending(void)
{
    static const ARGB Colors[] = { 0xFF3060C0, 0x803060C0, 0x4DF1A733, 0x01FFFFFF, 0x00FFFFFF };
    static const INT Eighths[] = { 0, 1, 3, 5, 7 };
    SETTINGS Settings = { TRUE, TRUE };
    INT i, j, k, Mode;

    for (i = 0; i < (INT)ARRAYSIZE(Formats); i++)
    {
        for (Mode = CompositingModeSourceOver; Mode <= CompositingModeSourceCopy; Mode++)
        {
            for (j = 0; j < (INT)ARRAYSIZE(Colors); j++)
            {
                GpBitmap *Bitmap = NULL;
                GpGraphics *Graphics = NULL;
                GpSolidFill *Brush = NULL;

                GdipCreateBitmapFromScan0(16, 16, 0, Formats[i].Format, NULL, &Bitmap);
                GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
                GdipGraphicsClear(Graphics, Formats[i].Background);
                Prepare(Graphics, &Settings);
                GdipSetCompositingMode(Graphics, Mode);
                GdipCreateSolidFill(Colors[j], &Brush);
                for (k = 0; k < (INT)ARRAYSIZE(Eighths); k++)
                    GdipFillRectangle(Graphics, (GpBrush *)Brush, 2 + Eighths[k] / 8.0f, k * 2, 9, 1);
                GdipDeleteBrush((GpBrush *)Brush);
                GdipDeleteGraphics(Graphics);

                for (k = 0; k < (INT)ARRAYSIZE(Eighths); k++)
                {
                    ARGB Edge = 0, Inside = 0, WantEdge, WantInside;

                    GdipBitmapGetPixel(Bitmap, 2, k * 2, &Edge);
                    GdipBitmapGetPixel(Bitmap, 6, k * 2, &Inside);
                    WantEdge = Blend(Formats[i].Background, Colors[j], 32 - Eighths[k] * 4, Mode);
                    WantInside = Blend(Formats[i].Background, Colors[j], 32, Mode);
                    if (Formats[i].Background >> 24 == 0xFF)
                    {
                        WantEdge |= 0xFF000000;
                        WantInside |= 0xFF000000;
                    }
                    WantEdge = Unpremultiply(WantEdge);
                    WantInside = Unpremultiply(WantInside);
                    ok(Edge == WantEdge, "format 0x%x, mode %d, color 0x%08lx, coverage %d/8: 0x%08lx, expected 0x%08lx\n",
                       Formats[i].Format, Mode, Colors[j], 8 - Eighths[k], Edge, WantEdge);
                    ok(Inside == WantInside, "format 0x%x, mode %d, color 0x%08lx, inside: 0x%08lx, expected 0x%08lx\n",
                       Formats[i].Format, Mode, Colors[j], Inside, WantInside);
                }
                GdipDisposeImage((GpImage *)Bitmap);
            }
        }
    }
}

static void TestImages(void)
{
    INT i, x, y, Mode, Wrong;
    GpBitmap *Source = NULL;
    ARGB Color, Want, FirstColor = 0, FirstWant = 0;

    GdipCreateBitmapFromScan0(32, 32, 0, PixelFormat32bppARGB, NULL, &Source);
    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++)
            GdipBitmapSetPixel(Source, x, y, (ARGB)(x * 8 + 7) << 24 | y * 8 << 16 | (255 - y * 7) << 8 | x * 5);

    for (i = 0; i < (INT)ARRAYSIZE(Formats); i++)
    {
        for (Mode = CompositingModeSourceOver; Mode <= CompositingModeSourceCopy; Mode++)
        {
            GpBitmap *Bitmap = NULL;
            GpGraphics *Graphics = NULL;

            GdipCreateBitmapFromScan0(32, 32, 0, Formats[i].Format, NULL, &Bitmap);
            GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
            GdipGraphicsClear(Graphics, Formats[i].Background);
            GdipSetCompositingMode(Graphics, Mode);
            GdipSetInterpolationMode(Graphics, InterpolationModeNearestNeighbor);
            GdipDrawImageRectI(Graphics, (GpImage *)Source, 0, 0, 32, 32);
            GdipDeleteGraphics(Graphics);
            for (y = Wrong = 0; y < 31; y++)
            {
                for (x = 0; x < 31; x++)
                {
                    GdipBitmapGetPixel(Source, x, y, &Color);
                    Want = Blend(Formats[i].Background, Color, 32, Mode);
                    if (Formats[i].Background >> 24 == 0xFF)
                        Want |= 0xFF000000;
                    Want = Unpremultiply(Want);
                    GdipBitmapGetPixel(Bitmap, x, y, &Color);
                    if (Color != Want && !Wrong++)
                    {
                        FirstColor = Color;
                        FirstWant = Want;
                    }
                }
            }
            ok(!Wrong, "image on format 0x%x, mode %d: %d pixels differ, the first is 0x%08lx, expected 0x%08lx\n",
               Formats[i].Format, Mode, Wrong, FirstColor, FirstWant);
            GdipDisposeImage((GpImage *)Bitmap);
        }
    }
    GdipDisposeImage((GpImage *)Source);
}

static void TestGradientOffset(void)
{
    GpRect Rect = { 0, 0, 16, 16 };
    INT y, HalfOffset, Got, Want;
    ARGB Color;

    for (HalfOffset = 0; HalfOffset < 2; HalfOffset++)
    {
        SETTINGS Settings = { FALSE, HalfOffset };
        GpBitmap *Bitmap = NULL;
        GpGraphics *Graphics = NULL;
        GpLineGradient *Brush = NULL;

        GdipCreateBitmapFromScan0(16, 16, 0, PixelFormat32bppARGB, NULL, &Bitmap);
        GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
        Prepare(Graphics, &Settings);
        GdipCreateLineBrushFromRectI(&Rect, 0xFF000000, 0xFFF0F0F0, LinearGradientModeVertical, WrapModeTile, &Brush);
        GdipFillRectangleI(Graphics, (GpBrush *)Brush, 0, 0, 16, 16);
        GdipDeleteBrush((GpBrush *)Brush);
        GdipDeleteGraphics(Graphics);
        for (y = 0; y < 16; y++)
        {
            Color = 0;
            GdipBitmapGetPixel(Bitmap, 8, y, &Color);
            Got = Color & 0xFF;
            Want = y * 15 + HalfOffset * 15 / 2;
            ok(Color >> 24 == 0xFF && abs(Got - Want) <= 1, "half offset %d, row %d: 0x%08lx, expected a gray of %d\n",
               HalfOffset, y, Color, Want);
        }
        GdipDisposeImage((GpImage *)Bitmap);
    }
}

static void TestRegion(void)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 24, BI_RGB } };
    GpRect First = { 6, 6, 30, 20 }, Second = { 20, 14, 24, 22 };
    GpGraphics *Graphics = NULL;
    GpSolidFill *Brush = NULL;
    GpRegion *Region = NULL;
    HBITMAP Bitmap, OldBitmap;
    HDC DC = CreateCompatibleDC(NULL);
    INT x, y, Wrong;
    PVOID Bits;

    Bitmap = CreateDIBSection(DC, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    OldBitmap = SelectObject(DC, Bitmap);
    PatBlt(DC, 0, 0, WIDTH, HEIGHT, WHITENESS);
    GdipCreateFromHDC(DC, &Graphics);
    GdipCreateSolidFill(0xFF000000, &Brush);
    GdipCreateRegionRectI(&First, &Region);
    GdipCombineRegionRectI(Region, &Second, CombineModeXor);
    GdipFillRegion(Graphics, (GpBrush *)Brush, Region);
    GdipDeleteRegion(Region);
    GdipDeleteBrush((GpBrush *)Brush);
    GdipDeleteGraphics(Graphics);
    GdiFlush();
    for (y = Wrong = 0; y < HEIGHT; y++)
    {
        for (x = 0; x < WIDTH; x++)
        {
            BOOL Inside = (x >= 6 && x < 36 && y >= 6 && y < 26) != (x >= 20 && x < 44 && y >= 14 && y < 36);

            Wrong += ((BYTE *)Bits)[y * WIDTH * 3 + x * 3] != (Inside ? 0 : 255);
        }
    }
    ok(!Wrong, "region: %d pixels differ\n", Wrong);
    SelectObject(DC, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(DC);
}

START_TEST(FillPixels)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR Token;
    GpStatus Status;

    Status = GdiplusStartup(&Token, &Input, NULL);
    ok(Status == Ok, "GdiplusStartup returned %d\n", Status);
    if (Status != Ok)
        return;

    TestPolygons();
    TestRectangles();
    TestCurves();
    TestBlending();
    TestImages();
    TestGradientOffset();
    TestRegion();

    GdiplusShutdown(Token);
}
