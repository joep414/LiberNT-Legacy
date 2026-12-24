/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that polygons and paths are filled in the mode SetPolyFillMode selects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SIZE 100
#define PAINTED 0x00000000
#define UNPAINTED 0x00FFFFFF

static const POINT Star[] = { { 50, 5 }, { 77, 90 }, { 5, 37 }, { 95, 37 }, { 23, 90 } };

static void AddStar(HDC hdc)
{
    BeginPath(hdc);
    Polygon(hdc, Star, _countof(Star));
    EndPath(hdc);
}

static void CheckStar(HDC hdc, const char *What, int Mode)
{
    COLORREF Center = GetPixel(hdc, 50, 50), Expected = Mode == WINDING ? PAINTED : UNPAINTED;

    ok(Center == Expected, "%s, mode %d: the center is 0x%06lx, expected 0x%06lx\n", What, Mode, Center, Expected);
    ok(GetPixel(hdc, 50, 25) == PAINTED, "%s, mode %d: the top arm is not painted\n", What, Mode);
    ok(GetPixel(hdc, 20, 41) == PAINTED, "%s, mode %d: the left arm is not painted\n", What, Mode);
    ok(GetPixel(hdc, 10, 80) == UNPAINTED, "%s, mode %d: the outside is painted\n", What, Mode);
    PatBlt(hdc, 0, 0, SIZE, SIZE, WHITENESS);
}

static void TestMode(HDC hdc, int Mode)
{
    HRGN hrgn;
    BOOL Ret;

    ok(SetPolyFillMode(hdc, Mode) != 0, "SetPolyFillMode(%d) failed\n", Mode);
    ok(GetPolyFillMode(hdc) == Mode, "GetPolyFillMode returned %d, expected %d\n", GetPolyFillMode(hdc), Mode);

    Ret = Polygon(hdc, Star, _countof(Star));
    ok(Ret, "Polygon failed\n");
    CheckStar(hdc, "Polygon", Mode);

    AddStar(hdc);
    Ret = FillPath(hdc);
    ok(Ret, "FillPath failed\n");
    CheckStar(hdc, "FillPath", Mode);

    AddStar(hdc);
    Ret = StrokeAndFillPath(hdc);
    ok(Ret, "StrokeAndFillPath failed\n");
    CheckStar(hdc, "StrokeAndFillPath", Mode);

    AddStar(hdc);
    hrgn = PathToRegion(hdc);
    ok(hrgn != NULL, "PathToRegion failed\n");
    ok(PtInRegion(hrgn, 50, 50) == (Mode == WINDING), "PathToRegion, mode %d: the center is on the wrong side\n", Mode);
    ok(PtInRegion(hrgn, 50, 25), "PathToRegion, mode %d: the top arm is missing\n", Mode);
    DeleteObject(hrgn);
}

START_TEST(PolyFillMode)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), SIZE, -SIZE, 1, 32, BI_RGB } };
    HBITMAP hbm, hbmOld;
    PVOID Bits;
    HDC hdc;
    int Saved;

    hdc = CreateCompatibleDC(NULL);
    hbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    ok(hdc != NULL && hbm != NULL, "No DC or bitmap\n");
    if (!hdc || !hbm)
        return;
    hbmOld = SelectObject(hdc, hbm);
    SelectObject(hdc, GetStockObject(BLACK_BRUSH));
    SelectObject(hdc, GetStockObject(NULL_PEN));
    PatBlt(hdc, 0, 0, SIZE, SIZE, WHITENESS);

    ok(GetPolyFillMode(hdc) == ALTERNATE, "A new DC has mode %d\n", GetPolyFillMode(hdc));
    TestMode(hdc, ALTERNATE);
    TestMode(hdc, WINDING);

    Saved = SaveDC(hdc);
    TestMode(hdc, ALTERNATE);
    RestoreDC(hdc, Saved);
    ok(GetPolyFillMode(hdc) == WINDING, "RestoreDC left mode %d\n", GetPolyFillMode(hdc));
    Polygon(hdc, Star, _countof(Star));
    CheckStar(hdc, "Polygon after RestoreDC", WINDING);

    SelectObject(hdc, hbmOld);
    DeleteObject(hbm);
    DeleteDC(hdc);
}
