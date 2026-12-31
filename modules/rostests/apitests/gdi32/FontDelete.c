/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DeleteObject on a font that a DC still uses
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#include "precomp.h"

#define WIDTH 200
#define HEIGHT 40

static PULONG g_Bits;

static HFONT Create(void)
{
    LOGFONTA Font = { -24 };

    strcpy(Font.lfFaceName, "Tahoma");
    return CreateFontIndirectA(&Font);
}

static UINT DrawnPixels(HDC Dc)
{
    UINT i, Count = 0;

    memset(g_Bits, 0, WIDTH * HEIGHT * sizeof(*g_Bits));
    SetTextColor(Dc, RGB(255, 255, 255));
    SetBkMode(Dc, TRANSPARENT);
    ok(TextOutA(Dc, 2, 2, "Create", 6), "TextOutA failed\n");
    GdiFlush();
    for (i = 0; i < WIDTH * HEIGHT; i++)
        Count += (g_Bits[i] & 0xffffff) != 0;
    return Count;
}

static void Test_Selected(HDC Dc, HDC OtherDc)
{
    HFONT Font = Create(), Old, Previous;
    LOGFONTA Info;
    TEXTMETRICA Metric;
    UINT Expected;
    int Saved;

    Old = SelectObject(Dc, Font);
    ok(Old != NULL, "SelectObject failed\n");
    Expected = DrawnPixels(Dc);
    ok(Expected != 0, "nothing was drawn\n");

    ok(DeleteObject(Font), "DeleteObject failed\n");
    ok_int(DrawnPixels(Dc), Expected);
    ok(GetCurrentObject(Dc, OBJ_FONT) == Font, "the font left the DC\n");
    ok(GetObjectA(Font, sizeof(Info), &Info) == sizeof(Info), "GetObjectA failed\n");
    ok(GetTextMetricsA(Dc, &Metric), "GetTextMetricsA failed\n");
    ok(DeleteObject(Font), "second DeleteObject failed\n");
    ok_int(DrawnPixels(Dc), Expected);

    Previous = SelectObject(OtherDc, Font);
    ok(Previous == NULL, "a deleted font was selected into another DC\n");
    ok(GetCurrentObject(OtherDc, OBJ_FONT) == GetStockObject(SYSTEM_FONT), "the other DC changed its font\n");

    /* A saved DC state uses the font too */
    Saved = SaveDC(Dc);
    ok(SelectObject(Dc, Old) == Font, "wrong previous font\n");
    ok(RestoreDC(Dc, Saved), "RestoreDC failed\n");
    ok(GetCurrentObject(Dc, OBJ_FONT) == Font, "the font did not come back\n");
    ok_int(DrawnPixels(Dc), Expected);

    ok(SelectObject(Dc, Old) == Font, "wrong previous font\n");
    GdiFlush();
    ok(GetObjectA(Font, sizeof(Info), &Info) == 0, "the font is still there\n");
    ok(SelectObject(Dc, Font) == NULL, "the font could be selected again\n");
    ok(!DeleteObject(Font), "the font could be deleted again\n");
}

static void Test_TwoDcs(HDC Dc)
{
    HFONT Font = Create(), Old;
    HDC OtherDc = CreateCompatibleDC(NULL);
    LOGFONTA Info;

    Old = SelectObject(Dc, Font);
    SelectObject(OtherDc, Font);
    ok(DeleteObject(Font), "DeleteObject failed\n");
    SelectObject(Dc, Old);
    GdiFlush();
    ok(GetObjectA(Font, sizeof(Info), &Info) == sizeof(Info), "the font went away while a DC used it\n");
    ok(DeleteDC(OtherDc), "DeleteDC failed\n");
    ok(GetObjectA(Font, sizeof(Info), &Info) == 0, "the font is still there\n");
}

static void Test_Leak(HDC Dc)
{
    DWORD Before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), After;
    HFONT Font, Old;
    UINT i;

    for (i = 0; i < 500; i++)
    {
        Font = Create();
        Old = SelectObject(Dc, Font);
        DeleteObject(Font);
        SelectObject(Dc, Old);
    }
    GdiFlush();
    After = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    ok(After <= Before + 5, "%lu objects before, %lu after\n", Before, After);
}

START_TEST(FontDelete)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32 } };
    HDC Dc = CreateCompatibleDC(NULL), OtherDc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&g_Bits, NULL, 0), OldBitmap;

    ok(Dc && OtherDc && Bitmap, "setup failed\n");
    if (!Dc || !OtherDc || !Bitmap)
        return;
    OldBitmap = SelectObject(Dc, Bitmap);
    Test_Selected(Dc, OtherDc);
    Test_TwoDcs(Dc);
    Test_Leak(Dc);
    SelectObject(Dc, OldBitmap);
    /* Without a DIB section the selection goes through the batch */
    Test_TwoDcs(Dc);
    Test_Leak(Dc);
    DeleteObject(Bitmap);
    DeleteDC(OtherDc);
    DeleteDC(Dc);
}
