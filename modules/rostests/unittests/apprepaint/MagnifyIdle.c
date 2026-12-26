/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that Magnifier only repaints when the magnified picture changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>
#include <shellapi.h>

static LONG g_Refreshes, g_Color;

static BOOL WINAPI
TestBitBlt(HDC hdc, INT x, INT y, INT cx, INT cy, HDC hdcSrc, INT x1, INT y1, DWORD rop)
{
    RECT rc = { x, y, x + cx, y + cy };
    HBRUSH hbr = CreateSolidBrush(g_Color);

    FillRect(hdc, &rc, hbr);
    DeleteObject(hbr);
    return TRUE;
}

static BOOL WINAPI
TestInvalidateRgn(HWND hwnd, HRGN hrgn, BOOL bErase)
{
    g_Refreshes++;
    return TRUE;
}

#define BitBlt TestBitBlt
#define InvalidateRgn TestInvalidateRgn
#define WinMain MagnifyMain
#include <magnifier.c>
#undef WinMain
#undef InvalidateRgn
#undef BitBlt

static LONG
Tick(BOOL Late)
{
    g_Refreshes = 0;
    lastTicks = GetTickCount() - (Late ? 10 * REPAINT_SPEED : 0);
    WndProc(hMainWnd, WM_TIMER, 1, 0);
    return g_Refreshes;
}

START_TEST(MagnifyIdle)
{
    HDC hdc;
    LONG Count;

    bFollowMouse = bFollowCaret = bFollowFocus = FALSE;
    uiZoom = 2;
    hDesktopWindow = GetDesktopWindow();
    hMainWnd = CreateWindowExW(WS_EX_NOACTIVATE, L"Static", NULL, WS_POPUP | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL,
                               NULL, NULL);
    if (!hMainWnd)
    {
        skip("no window\n");
        return;
    }
    cp.x = cp.y = 400;
    g_Color = RGB(10, 20, 30);
    hdc = GetDC(hMainWnd);
    Draw(hdc);
    Count = Tick(FALSE);
    ok(Count == 0, "%ld refreshes before the repaint time\n", Count);
    Count = Tick(TRUE);
    ok(Count == 0, "%ld refreshes of an unchanged picture\n", Count);
    Count = Tick(TRUE);
    ok(Count == 0, "%ld refreshes of an unchanged picture, second time\n", Count);
    g_Color = RGB(200, 20, 30);
    Count = Tick(TRUE);
    ok(Count == 1, "%ld refreshes of a changed picture\n", Count);
    Draw(hdc);
    ok(GetPixel(hdc, 100, 50) == (COLORREF)g_Color, "drew %lx\n", GetPixel(hdc, 100, 50));
    Count = Tick(TRUE);
    ok(Count == 0, "%ld refreshes after the change\n", Count);
    uiZoom = 4;
    bRecreateOffscreenDC = TRUE;
    Count = Tick(TRUE);
    ok(Count == 1, "%ld refreshes after a zoom\n", Count);
    ReleaseDC(hMainWnd, hdc);
    DestroyWindow(hMainWnd);
}

const struct test winetest_testlist[] =
{
    { "MagnifyIdle", func_MagnifyIdle },
    { 0, 0 }
};
