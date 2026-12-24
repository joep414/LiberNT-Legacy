/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the points GdipFlattenPath returns and that pens follow a curve whose middle is on its chord
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <math.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>

/* The expected points were recorded on Windows 11. */
static const GpPointF ScurveIn[] =
{
    { 4.0f, 4.0f }, { 60.0f, 4.0f }, { 4.0f, 44.0f }, { 60.0f, 44.0f }
};
static const BYTE ScurveInTypes[] = { 0x00, 0x03, 0x03, 0x03 };
static const GpPointF ScurveOut[] =
{
    { 4.0f, 4.0f }, { 8.9375f, 4.125f }, { 13.25f, 4.4375f }, { 17.0f, 5.0f },
    { 20.1875f, 5.75f }, { 22.875f, 6.625f }, { 25.1875f, 7.6875f }, { 27.0f, 8.875f },
    { 28.5f, 10.25f }, { 30.5f, 13.25f }, { 31.5625f, 16.6875f }, { 31.9375f, 20.25f },
    { 32.0f, 24.0f }, { 32.0625f, 27.75f }, { 32.4375f, 31.375f }, { 33.5f, 34.75f },
    { 35.5f, 37.75f }, { 37.0f, 39.125f }, { 38.8125f, 40.3125f }, { 41.125f, 41.375f },
    { 43.8125f, 42.3125f }, { 47.0f, 43.0f }, { 50.75f, 43.5625f }, { 55.0625f, 43.875f },
    { 60.0f, 44.0f }
};
static const BYTE ScurveOutTypes[] =
{
    0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
    0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01
};

static const GpPointF CoarseScurveIn[] =
{
    { 4.0f, 4.0f }, { 60.0f, 4.0f }, { 4.0f, 44.0f }, { 60.0f, 44.0f }
};
static const BYTE CoarseScurveInTypes[] = { 0x00, 0x03, 0x03, 0x03 };
static const GpPointF CoarseScurveOut[] =
{
    { 4.0f, 4.0f }, { 13.25f, 4.5f }, { 20.25f, 5.75f }, { 25.25f, 7.75f },
    { 28.5f, 10.25f }, { 31.5f, 16.75f }, { 32.0f, 24.0f }, { 32.5f, 31.25f },
    { 35.5f, 37.75f }, { 38.75f, 40.25f }, { 43.75f, 42.25f }, { 50.75f, 43.5f },
    { 60.0f, 44.0f }
};
static const BYTE CoarseScurveOutTypes[] =
{
    0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01
};

static const GpPointF LinesIn[] =
{
    { 1.3f, 1.3f }, { 10.33f, 1.31f }, { 20.77f, 9.03f }
};
static const BYTE LinesInTypes[] = { 0x00, 0x01, 0x81 };
static const GpPointF LinesOut[] =
{
    { 1.29999995f, 1.29999995f }, { 10.3299999f, 1.30999994f }, { 20.7700005f, 9.02999973f }
};
static const BYTE LinesOutTypes[] =
{
    0x00, 0x01, 0x81
};

static const GpPointF LinecurvelineIn[] =
{
    { 1.3f, 1.3f }, { 10.33f, 1.31f }, { 12.11f, 4.77f }, { 13.13f, 8.88f },
    { 17.03f, 9.01f }, { 20.77f, 9.03f }, { 22.22f, 3.33f }
};
static const BYTE LinecurvelineInTypes[] = { 0x00, 0x01, 0x03, 0x03, 0x03, 0x01, 0x01 };
static const GpPointF LinecurvelineOut[] =
{
    { 1.3125f, 1.3125f }, { 10.375f, 1.3125f }, { 11.625f, 4.0f }, { 12.9375f, 6.4375f },
    { 14.625f, 8.3125f }, { 17.0625f, 9.0625f }, { 20.8125f, 9.0625f }, { 22.25f, 3.375f }
};
static const BYTE LinecurvelineOutTypes[] =
{
    0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01
};

static const GpPointF ClosedcurvesIn[] =
{
    { 10.33f, 1.31f }, { 12.11f, 4.77f }, { 13.13f, 8.88f }, { 17.03f, 9.01f },
    { 20.3f, 9.2f }, { 25.1f, 3.3f }, { 30.03f, 2.02f }
};
static const BYTE ClosedcurvesInTypes[] = { 0x00, 0x03, 0x03, 0x03, 0x03, 0x03, 0x83 };
static const GpPointF ClosedcurvesOut[] =
{
    { 10.375f, 1.3125f }, { 11.625f, 4.0f }, { 12.9375f, 6.4375f }, { 14.625f, 8.3125f },
    { 17.0625f, 9.0625f }, { 18.375f, 8.875f }, { 19.75f, 8.25f }, { 22.9375f, 6.125f },
    { 26.375f, 3.6875f }, { 28.25f, 2.75f }, { 30.0625f, 2.0625f }
};
static const BYTE ClosedcurvesOutTypes[] =
{
    0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x81
};

static const GpPointF NegativeflatnessIn[] =
{
    { 22.0f, 7.85000038f }, { 22.0f, 10.9151802f }, { 17.366148f, 13.4000006f }, { 11.6500006f, 13.4000006f },
    { 5.93385315f, 13.4000006f }, { 1.29999995f, 10.9151802f }, { 1.29999995f, 7.85000038f }, { 1.29999995f, 4.7848196f },
    { 5.93385315f, 2.29999995f }, { 11.6500006f, 2.29999995f }, { 17.366148f, 2.29999995f }, { 22.0f, 4.7848196f },
    { 22.0f, 7.85000038f }
};
static const BYTE NegativeflatnessInTypes[] = { 0x00, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x83 };
static const GpPointF NegativeflatnessOut[] =
{
    { 22.0f, 7.75f }, { 21.25f, 9.75f }, { 19.0f, 11.5f }, { 11.5f, 13.25f },
    { 4.25f, 11.5f }, { 2.0f, 9.75f }, { 1.25f, 7.75f }, { 2.0f, 5.5f },
    { 4.25f, 3.75f }, { 11.5f, 2.25f }, { 19.0f, 3.75f }, { 21.25f, 5.5f },
    { 22.0f, 7.75f }
};
static const BYTE NegativeflatnessOutTypes[] =
{
    0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x81
};

static const GpPointF FlatnessZeroIn[] =
{
    { 4.0f, 4.0f }, { 60.0f, 4.0f }, { 4.0f, 44.0f }, { 60.0f, 44.0f }
};
static const BYTE FlatnessZeroInTypes[] = { 0x00, 0x03, 0x03, 0x03 };
static const GpPointF FlatnessZeroOut[] =
{
    { 0.0f, 0.0f }, { 0.0f, 0.0f }
};
static const BYTE FlatnessZeroOutTypes[] =
{
    0x00, 0x01
};

static const GpPointF HugeflatnessIn[] =
{
    { 4.0f, 4.0f }, { 60.0f, 4.0f }, { 4.0f, 44.0f }, { 60.0f, 44.0f }
};
static const BYTE HugeflatnessInTypes[] = { 0x00, 0x03, 0x03, 0x03 };
static const GpPointF HugeflatnessOut[] =
{
    { 25.0f, 25.0f }, { 75.0f, 50.0f }
};
static const BYTE HugeflatnessOutTypes[] =
{
    0x00, 0x01
};

static const GpPointF WidecurveIn[] =
{
    { 0.0f, 0.0f }, { 2000.0f, 100.0f }, { 18100.0f, 3010.0f }, { 24000.0f, 500.0f }
};
static const BYTE WidecurveInTypes[] = { 0x00, 0x03, 0x03, 0x03 };
static const GpPointF WidecurveOut[] =
{
    { 0.0f, 0.0f }, { 228.0f, 16.0f }, { 536.0f, 48.0f }, { 916.0f, 96.0f },
    { 1364.0f, 152.0f }, { 1876.0f, 220.0f }, { 2452.0f, 300.0f }, { 3084.0f, 384.0f },
    { 3764.0f, 472.0f }, { 4492.0f, 568.0f }, { 5264.0f, 668.0f }, { 6072.0f, 764.0f },
    { 6916.0f, 864.0f }, { 7788.0f, 960.0f }, { 8688.0f, 1056.0f }, { 10536.0f, 1228.0f },
    { 12432.0f, 1372.0f }, { 14340.0f, 1472.0f }, { 16220.0f, 1516.0f }, { 17140.0f, 1516.0f },
    { 18040.0f, 1496.0f }, { 18916.0f, 1456.0f }, { 19764.0f, 1396.0f }, { 20580.0f, 1312.0f },
    { 21356.0f, 1204.0f }, { 22092.0f, 1068.0f }, { 22780.0f, 908.0f }, { 23416.0f, 720.0f },
    { 24000.0f, 500.0f }
};
static const BYTE WidecurveOutTypes[] =
{
    0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
    0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01
};

static const GpPointF LargecurveIn[] =
{
    { 0.0f, 0.0f }, { 400.0f, 20.0f }, { 700.0f, 60.0f }, { 1100.0f, 35.0f }
};
static const BYTE LargecurveInTypes[] = { 0x00, 0x03, 0x03, 0x03 };
static const GpPointF LargecurveOut[] =
{
    { 0.0f, 0.0f }, { 73.875f, 3.9375f }, { 145.6875f, 8.25f }, { 215.75f, 12.8125f },
    { 284.375f, 17.4375f }, { 351.8125f, 22.0f }, { 418.375f, 26.4375f }, { 550.0f, 34.375f },
    { 681.625f, 40.1875f }, { 748.1875f, 42.0f }, { 815.625f, 42.875f }, { 884.25f, 42.75f },
    { 954.3125f, 41.5f }, { 1026.125f, 38.9375f }, { 1100.0f, 35.0f }
};
static const BYTE LargecurveOutTypes[] =
{
    0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01
};

static const struct
{
    const char *Name;
    REAL Flatness;
    const GpPointF *In;
    const BYTE *InTypes;
    INT InCount;
    const GpPointF *Out;
    const BYTE *OutTypes;
    INT OutCount;
} Paths[] =
{
    { "S curve", 0.25f, ScurveIn, ScurveInTypes, ARRAYSIZE(ScurveIn),
      ScurveOut, ScurveOutTypes, ARRAYSIZE(ScurveOut) },
    { "coarse S curve", 1.0f, CoarseScurveIn, CoarseScurveInTypes, ARRAYSIZE(CoarseScurveIn),
      CoarseScurveOut, CoarseScurveOutTypes, ARRAYSIZE(CoarseScurveOut) },
    { "lines", 0.25f, LinesIn, LinesInTypes, ARRAYSIZE(LinesIn),
      LinesOut, LinesOutTypes, ARRAYSIZE(LinesOut) },
    { "line, curve, line", 0.25f, LinecurvelineIn, LinecurvelineInTypes, ARRAYSIZE(LinecurvelineIn),
      LinecurvelineOut, LinecurvelineOutTypes, ARRAYSIZE(LinecurvelineOut) },
    { "closed curves", 0.25f, ClosedcurvesIn, ClosedcurvesInTypes, ARRAYSIZE(ClosedcurvesIn),
      ClosedcurvesOut, ClosedcurvesOutTypes, ARRAYSIZE(ClosedcurvesOut) },
    { "negative flatness", -1.0f, NegativeflatnessIn, NegativeflatnessInTypes, ARRAYSIZE(NegativeflatnessIn),
      NegativeflatnessOut, NegativeflatnessOutTypes, ARRAYSIZE(NegativeflatnessOut) },
    { "flatness 0", 0.0f, FlatnessZeroIn, FlatnessZeroInTypes, ARRAYSIZE(FlatnessZeroIn),
      FlatnessZeroOut, FlatnessZeroOutTypes, ARRAYSIZE(FlatnessZeroOut) },
    { "huge flatness", 100.0f, HugeflatnessIn, HugeflatnessInTypes, ARRAYSIZE(HugeflatnessIn),
      HugeflatnessOut, HugeflatnessOutTypes, ARRAYSIZE(HugeflatnessOut) },
    { "wide curve", 16.0f, WidecurveIn, WidecurveInTypes, ARRAYSIZE(WidecurveIn),
      WidecurveOut, WidecurveOutTypes, ARRAYSIZE(WidecurveOut) },
    { "large curve", 0.25f, LargecurveIn, LargecurveInTypes, ARRAYSIZE(LargecurveIn),
      LargecurveOut, LargecurveOutTypes, ARRAYSIZE(LargecurveOut) },
};

static void TestFlatten(BOOL Positive)
{
    static GpPointF Points[256];
    static BYTE Types[256];
    INT i, j, Count, WrongPoints, WrongTypes, First;
    GpStatus Status;
    GpPath *Path;

    for (i = 0; i < (INT)ARRAYSIZE(Paths); i++)
    {
        if ((Paths[i].Flatness > 0.0f) != Positive)
            continue;

        Path = NULL;
        Status = GdipCreatePath2(Paths[i].In, Paths[i].InTypes, Paths[i].InCount, FillModeAlternate, &Path);
        ok(Status == Ok, "%s: GdipCreatePath2 returned %d\n", Paths[i].Name, Status);
        Status = GdipFlattenPath(Path, NULL, Paths[i].Flatness);
        ok(Status == Ok, "%s: GdipFlattenPath returned %d\n", Paths[i].Name, Status);
        Count = 0;
        GdipGetPointCount(Path, &Count);
        ok(Count == Paths[i].OutCount, "%s: %d points, expected %d\n", Paths[i].Name, Count, Paths[i].OutCount);
        if (Count == Paths[i].OutCount)
        {
            GdipGetPathPoints(Path, Points, Count);
            GdipGetPathTypes(Path, Types, Count);
            for (j = WrongPoints = WrongTypes = First = 0; j < Count; j++)
            {
                WrongTypes += Types[j] != Paths[i].OutTypes[j];
                if ((fabsf(Points[j].X - Paths[i].Out[j].X) > 0.001f ||
                     fabsf(Points[j].Y - Paths[i].Out[j].Y) > 0.001f) && !WrongPoints++)
                    First = j;
            }
            ok(!WrongTypes, "%s: %d types differ\n", Paths[i].Name, WrongTypes);
            ok(!WrongPoints, "%s: %d points differ, the first is %d at %.4f, %.4f, expected %.4f, %.4f\n",
               Paths[i].Name, WrongPoints, First, Points[First].X, Points[First].Y,
               Paths[i].Out[First].X, Paths[i].Out[First].Y);
        }
        GdipDeletePath(Path);
    }
}

static void TestPenOnCurve(void)
{
    static const POINT On[] = { { 17, 4 }, { 28, 10 }, { 35, 37 }, { 46, 43 } };
    static const POINT Off[] = { { 17, 13 }, { 28, 21 }, { 35, 26 }, { 46, 34 } };
    INT i, Antialias;
    ARGB Color;

    for (Antialias = 0; Antialias < 2; Antialias++)
    {
        GpBitmap *Bitmap = NULL;
        GpGraphics *Graphics = NULL;
        GpPen *Pen = NULL;
        GpStatus Status;

        GdipCreateBitmapFromScan0(64, 48, 0, PixelFormat32bppARGB, NULL, &Bitmap);
        GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
        GdipSetSmoothingMode(Graphics, Antialias ? SmoothingModeAntiAlias : SmoothingModeNone);
        GdipCreatePen1(0xFF000000, 4.0f, UnitPixel, &Pen);
        Status = GdipDrawBezierI(Graphics, Pen, 4, 4, 60, 4, 4, 44, 60, 44);
        ok(Status == Ok, "GdipDrawBezierI returned %d\n", Status);
        GdipDeletePen(Pen);
        GdipDeleteGraphics(Graphics);
        for (i = 0; i < (INT)ARRAYSIZE(On); i++)
        {
            Color = 0;
            GdipBitmapGetPixel(Bitmap, On[i].x, On[i].y, &Color);
            ok(Color >> 24 >= 0x80, "antialias %d: 0x%08lx at %ld, %ld on the curve\n", Antialias, Color, On[i].x, On[i].y);
            GdipBitmapGetPixel(Bitmap, Off[i].x, Off[i].y, &Color);
            ok(Color == 0, "antialias %d: 0x%08lx at %ld, %ld on the chord\n", Antialias, Color, Off[i].x, Off[i].y);
        }
        GdipDisposeImage((GpImage *)Bitmap);
    }
}

static void RunTests(BOOL Positive)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR Token;
    GpStatus Status;

    Status = GdiplusStartup(&Token, &Input, NULL);
    ok(Status == Ok, "GdiplusStartup returned %d\n", Status);
    if (Status != Ok)
        return;

    TestFlatten(Positive);
    if (Positive)
        TestPenOnCurve();

    GdiplusShutdown(Token);
}

START_TEST(FlattenPath)
{
    RunTests(TRUE);
}

START_TEST(FlattenPathNoTolerance)
{
    RunTests(FALSE);
}
