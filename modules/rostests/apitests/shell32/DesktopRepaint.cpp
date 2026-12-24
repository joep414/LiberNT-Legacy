/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the wallpaper never shows without the icons while the desktop paints itself again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <commctrl.h>

#define ROUNDS 30
#define AREA_SIZE 64

static BOOL CALLBACK
FindDesktopList(HWND hwnd, LPARAM lParam)
{
    HWND View = FindWindowExW(hwnd, NULL, L"SHELLDLL_DefView", NULL);
    HWND List = View ? FindWindowExW(View, NULL, WC_LISTVIEWW, NULL) : NULL;

    if (!List)
        return TRUE;
    *(HWND *)lParam = List;
    return FALSE;
}

static void
Capture(HDC Memory, HDC Screen, const POINT *Area, DWORD *Bits, DWORD *Copy)
{
    BitBlt(Memory, 0, 0, AREA_SIZE, AREA_SIZE, Screen, Area->x, Area->y, SRCCOPY);
    GdiFlush();
    CopyMemory(Copy, Bits, AREA_SIZE * AREA_SIZE * sizeof(DWORD));
}

START_TEST(DesktopRepaint)
{
    static DWORD Before[AREA_SIZE * AREA_SIZE], Now[AREA_SIZE * AREA_SIZE];
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), AREA_SIZE, -AREA_SIZE, 1, 32, BI_RGB } };
    HWND List = NULL;
    HDC Screen, Memory;
    HBITMAP Bitmap;
    DWORD *Bits, Start;
    POINT Area = { 0, 0 }, Middle;
    UINT Round, Captures = 0, Different = 0, i;
    BOOL Plain = TRUE;

    EnumWindows(FindDesktopList, (LPARAM)&List);
    if (!List)
    {
        skip("There is no desktop view\n");
        return;
    }

    ClientToScreen(List, &Area);
    Middle.x = Area.x + AREA_SIZE / 2;
    Middle.y = Area.y + AREA_SIZE / 2;
    if (WindowFromPoint(Middle) != List || SendMessageW(List, LVM_GETITEMCOUNT, 0, 0) == 0)
    {
        skip("The first icon of the desktop is not visible\n");
        return;
    }

    Screen = GetDC(NULL);
    Memory = CreateCompatibleDC(Screen);
    Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    SelectObject(Memory, Bitmap);
    Capture(Memory, Screen, &Area, Bits, Before);
    for (i = 1; i < _countof(Before); i++)
        Plain = Plain && Before[i] == Before[0];
    ok(!Plain, "The area of the first icon has one color only\n");

    for (Round = 0; Round < ROUNDS; Round++)
    {
        RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE);
        Start = GetTickCount();
        do
        {
            Capture(Memory, Screen, &Area, Bits, Now);
            Captures++;
            if (memcmp(Before, Now, sizeof(Before)) != 0)
                Different++;
        } while (GetTickCount() - Start < 60);
    }
    trace("%u captures, %u without the icon\n", Captures, Different);
    ok(Different == 0, "%u of %u captures show the desktop without its icon\n", Different, Captures);

    DeleteDC(Memory);
    DeleteObject(Bitmap);
    ReleaseDC(NULL, Screen);
}
