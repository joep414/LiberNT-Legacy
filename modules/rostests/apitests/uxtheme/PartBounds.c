/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the parts of a scroll bar are drawn inside their rectangle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <windowsx.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include <vssym32.h>

#define SIZE_X 96
#define SIZE_Y 96
#define BORDER 16
#define FILL 0x00FF00FF

static ULONG *Bits;

static void TestPart(HTHEME Theme, HDC Dc, HDC Target, int Part, int State, int Width, int Height, int Round)
{
    RECT Rect = { BORDER, BORDER, BORDER + Width, BORDER + Height }, All = { 0, 0, SIZE_X, SIZE_Y };
    HBRUSH Brush = CreateSolidBrush(RGB(255, 0, 255));
    int x, y, Outside = 0, FirstX = -1, FirstY = -1;
    ULONG Pixel = 0;
    POINT Point;
    HRESULT Result;

    FillRect(Target, &All, Brush);
    DeleteObject(Brush);
    Result = DrawThemeBackground(Theme, Target, Part, State, &Rect, NULL);
    ok(Result == S_OK, "part %d state %d %dx%d: DrawThemeBackground returned 0x%lx\n", Part, State, Width, Height, Result);
    if (Target != Dc)
        BitBlt(Dc, 0, 0, SIZE_X, SIZE_Y, Target, 0, 0, SRCCOPY);
    GdiFlush();
    for (y = 0; y < SIZE_Y; y++)
    {
        for (x = 0; x < SIZE_X; x++)
        {
            Point.x = x;
            Point.y = y;
            if (PtInRect(&Rect, Point) || (Bits[y * SIZE_X + x] & 0xFFFFFF) == FILL)
                continue;
            if (!Outside++)
            {
                FirstX = x - BORDER;
                FirstY = y - BORDER;
                Pixel = Bits[y * SIZE_X + x] & 0xFFFFFF;
            }
        }
    }
    ok(Outside == 0, "%s, part %d state %d %dx%d, draw %d: %d pixels outside the part, first %06lx at %d,%d\n",
       Target == Dc ? "bitmap" : "screen", Part, State, Width, Height, Round, Outside, Pixel, FirstX, FirstY);
}

START_TEST(PartBounds)
{
    static const struct { int Part; int Width; int Height; } Parts[] =
    {
        { SBP_THUMBBTNHORZ, 53, 17 }, { SBP_THUMBBTNHORZ, 56, 17 }, { SBP_THUMBBTNHORZ, 8, 17 },
        { SBP_THUMBBTNVERT, 17, 37 }, { SBP_THUMBBTNVERT, 17, 46 }, { SBP_THUMBBTNVERT, 17, 8 },
        { SBP_LOWERTRACKHORZ, 60, 17 }, { SBP_UPPERTRACKHORZ, 1, 17 },
        { SBP_LOWERTRACKVERT, 17, 60 }, { SBP_UPPERTRACKVERT, 17, 1 },
        { SBP_GRIPPERHORZ, 53, 17 }, { SBP_GRIPPERVERT, 17, 46 }, { SBP_ARROWBTN, 17, 17 },
    };
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), SIZE_X, -SIZE_Y, 1, 32, BI_RGB } };
    HBITMAP Bitmap, OldBitmap;
    HTHEME Theme;
    HWND Wnd;
    HDC Dc, Screen;
    UINT i;
    int Round;

    Wnd = CreateWindowExW(WS_EX_TOPMOST, L"Static", L"PartBounds", WS_POPUP | WS_VISIBLE, 0, 0, SIZE_X, SIZE_Y, NULL, NULL, NULL, NULL);
    ok(Wnd != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Wnd)
        return;
    Theme = OpenThemeData(Wnd, L"SCROLLBAR");
    if (!Theme)
    {
        skip("No visual style\n");
        DestroyWindow(Wnd);
        return;
    }
    Screen = GetDC(Wnd);
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed, error %lu\n", GetLastError());
    if (Bitmap)
    {
        OldBitmap = SelectBitmap(Dc, Bitmap);
        for (i = 0; i < ARRAYSIZE(Parts); i++)
        {
            for (Round = 0; Round < 3; Round++)
                TestPart(Theme, Dc, Dc, Parts[i].Part, 1, Parts[i].Width, Parts[i].Height, Round);
            TestPart(Theme, Dc, Screen, Parts[i].Part, 1, Parts[i].Width, Parts[i].Height, Round);
        }
        SelectBitmap(Dc, OldBitmap);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
    ReleaseDC(Wnd, Screen);
    CloseThemeData(Theme);
    DestroyWindow(Wnd);
}
