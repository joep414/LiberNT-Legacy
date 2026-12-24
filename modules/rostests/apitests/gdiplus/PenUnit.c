/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check which units GdipSetPenUnit accepts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>

START_TEST(PenUnit)
{
    struct GdiplusStartupInput Input = { 1 };
    ULONG_PTR Token;
    GpStatus Status;
    INT Start, Unit;

    if (GdiplusStartup(&Token, &Input, NULL) != Ok)
    {
        skip("GdiplusStartup failed\n");
        return;
    }

    Status = GdipSetPenUnit(NULL, UnitPixel);
    ok(Status == InvalidParameter, "No pen: status %d\n", Status);

    for (Start = UnitWorld; Start <= UnitPixel; Start += UnitPixel - UnitWorld)
    {
        for (Unit = -1; Unit <= UnitMillimeter + 2; Unit++)
        {
            BOOL Valid = Unit >= UnitWorld && Unit <= UnitMillimeter && Unit != UnitDisplay;
            GpUnit Actual = -2;
            REAL Width = 0.0f;
            GpPen *Pen = NULL;

            Status = GdipCreatePen1(0xff000000, 2.5f, Start, &Pen);
            ok(Status == Ok, "GdipCreatePen1 returned %d\n", Status);
            Status = GdipSetPenUnit(Pen, Unit);
            ok(Status == (Valid ? Ok : InvalidParameter), "From %d to %d: status %d\n", Start, Unit, Status);
            GdipGetPenUnit(Pen, &Actual);
            ok(Actual == (Valid ? Unit : Start), "From %d to %d: unit %d\n", Start, Unit, Actual);
            GdipGetPenWidth(Pen, &Width);
            ok(Width == 2.5f, "From %d to %d: width %f\n", Start, Unit, Width);
            GdipDeletePen(Pen);
        }
    }

    GdiplusShutdown(Token);
}
