/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a canvas reuses its fonts and bitmaps for text without changing the picture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellframe.h"
#include <apitest.h>

using namespace ShellFrame;

#define WIDTH 400
#define HEIGHT 400

UINT PatchImport(PVOID Old, PVOID New);

typedef HFONT (WINAPI *CREATE_FONT)(const LOGFONTW *);
typedef HBITMAP (WINAPI *CREATE_DIB)(HDC, const BITMAPINFO *, UINT, PVOID *, HANDLE, DWORD);

struct Item
{
    LPCWSTR Text;
    RECT Rc;
    int Font;
    COLORREF Color;
    UINT Format;
    BOOL Complex;
};

static const Item Items[] =
{
    { L"The widest and tallest line of all", { 0, 0, 400, 60 }, 0, RGB(0, 0, 0), DT_SINGLELINE | DT_VCENTER | DT_CENTER, FALSE },
    { L"7", { 10, 70, 80, 110 }, 1, RGB(20, 20, 20), DT_SINGLELINE | DT_VCENTER | DT_CENTER, FALSE },
    { L"Wg", { 90, 70, 200, 110 }, 1, RGB(255, 255, 255), DT_SINGLELINE | DT_VCENTER | DT_CENTER, FALSE },
    { L"left", { 210, 70, 390, 110 }, 2, RGB(0, 0, 0), DT_SINGLELINE | DT_VCENTER | DT_LEFT, FALSE },
    { L"right", { 10, 120, 200, 150 }, 2, RGB(200, 0, 0), DT_SINGLELINE | DT_VCENTER | DT_RIGHT, FALSE },
    { L"clipped by a region", { 210, 120, 390, 150 }, 0, RGB(0, 0, 80), DT_SINGLELINE | DT_VCENTER | DT_LEFT, TRUE },
    { L"two lines of\ntext", { 10, 160, 200, 215 }, 1, RGB(0, 90, 0), DT_LEFT, FALSE },
    { L"after the region", { 210, 160, 390, 200 }, 0, RGB(0, 0, 0), DT_SINGLELINE | DT_VCENTER | DT_LEFT, FALSE },
    { L"far too long for the little box", { 10, 230, 90, 260 }, 2, RGB(0, 0, 0), DT_SINGLELINE | DT_END_ELLIPSIS, FALSE },
    { L"8", { 100, 230, 130, 260 }, 1, RGB(20, 20, 20), DT_SINGLELINE | DT_VCENTER | DT_CENTER, FALSE },
};

static CREATE_FONT g_CreateFont;
static CREATE_DIB g_CreateDib;
static LONG g_Fonts, g_Dibs;

static HFONT WINAPI
HookCreateFont(const LOGFONTW *Font)
{
    g_Fonts++;
    return g_CreateFont(Font);
}

static HBITMAP WINAPI
HookCreateDib(HDC Dc, const BITMAPINFO *Info, UINT Usage, PVOID *Bits, HANDLE Section, DWORD Offset)
{
    g_Dibs++;
    return g_CreateDib(Dc, Info, Usage, Bits, Section, Offset);
}

static void
Draw(HDC Target, const HFONT *Fonts, int First, int Count)
{
    RECT Bounds = { 0, 0, WIDTH, HEIGHT };
    Canvas Surface(Target, Bounds);

    Surface.Fill(Bounds, RGB(230, 235, 240));
    for (int i = First; i < First + Count; i++)
    {
        const Item &item = Items[i];
        HRGN Region = NULL;

        if (item.Complex)
        {
            HRGN Hole = CreateRectRgn(item.Rc.left + 20, item.Rc.top, item.Rc.left + 50, item.Rc.top + 18);

            Region = CreateRectRgnIndirect(&item.Rc);
            CombineRgn(Region, Region, Hole, RGN_DIFF);
            DeleteObject(Hole);
            SelectClipRgn(Surface.Dc(), Region);
        }
        Surface.Text(item.Text, item.Rc, Fonts[item.Font], item.Color, item.Format);
        if (Region)
        {
            SelectClipRgn(Surface.Dc(), NULL);
            DeleteObject(Region);
        }
    }
}

START_TEST(TextReuse)
{
    static const BYTE Qualities[] = { DEFAULT_QUALITY, CLEARTYPE_QUALITY, ANTIALIASED_QUALITY };
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    HMODULE Gdi = GetModuleHandleW(L"gdi32.dll");
    ULONG *Shared = NULL, *Alone = NULL;
    HDC SharedDc, AloneDc;
    HBITMAP SharedBitmap, AloneBitmap;
    HGDIOBJ OldShared, OldAlone;
    HFONT Fonts[ARRAYSIZE(Qualities)];

    ok(Startup(), "Startup failed\n");
    for (UINT i = 0; i < ARRAYSIZE(Qualities); i++)
        Fonts[i] = CreateFontW(-14 - 4 * (int)i, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, Qualities[i],
                               DEFAULT_PITCH, L"Arial");
    SharedDc = CreateCompatibleDC(NULL);
    AloneDc = CreateCompatibleDC(NULL);
    SharedBitmap = CreateDIBSection(SharedDc, &Info, DIB_RGB_COLORS, (PVOID *)&Shared, NULL, 0);
    AloneBitmap = CreateDIBSection(AloneDc, &Info, DIB_RGB_COLORS, (PVOID *)&Alone, NULL, 0);
    OldShared = SelectObject(SharedDc, SharedBitmap);
    OldAlone = SelectObject(AloneDc, AloneBitmap);
    g_CreateFont = (CREATE_FONT)GetProcAddress(Gdi, "CreateFontIndirectW");
    g_CreateDib = (CREATE_DIB)GetProcAddress(Gdi, "CreateDIBSection");
    ok(PatchImport((PVOID)g_CreateFont, (PVOID)HookCreateFont) == 1, "CreateFontIndirectW is not imported\n");
    ok(PatchImport((PVOID)g_CreateDib, (PVOID)HookCreateDib) == 1, "CreateDIBSection is not imported\n");

    Draw(SharedDc, Fonts, 0, ARRAYSIZE(Items));
    ok(g_Fonts > 0 && g_Fonts <= 6, "%ld fonts for %d texts in 3 fonts\n", g_Fonts, (int)ARRAYSIZE(Items));
    ok(g_Dibs == 3, "%ld bitmaps for %d texts\n", g_Dibs, (int)ARRAYSIZE(Items));

    PatchImport((PVOID)HookCreateFont, (PVOID)g_CreateFont);
    PatchImport((PVOID)HookCreateDib, (PVOID)g_CreateDib);
    for (UINT i = 0; i < ARRAYSIZE(Items); i++)
    {
        int Different = 0, Inked = 0;

        Draw(AloneDc, Fonts, i, 1);
        GdiFlush();
        for (int y = Items[i].Rc.top; y < Items[i].Rc.bottom; y++)
        {
            for (int x = Items[i].Rc.left; x < Items[i].Rc.right; x++)
            {
                Different += ((Shared[y * WIDTH + x] ^ Alone[y * WIDTH + x]) & 0xFFFFFF) != 0;
                Inked += (Alone[y * WIDTH + x] & 0xFFFFFF) != 0xE6EBF0;
            }
        }
        ok(Inked != 0, "text %u is empty\n", i);
        ok(Different == 0, "text %u: %d pixels differ on a shared canvas\n", i, Different);
    }

    SelectObject(SharedDc, OldShared);
    SelectObject(AloneDc, OldAlone);
    DeleteObject(SharedBitmap);
    DeleteObject(AloneBitmap);
    DeleteDC(SharedDc);
    DeleteDC(AloneDc);
    for (HFONT Font : Fonts)
        DeleteObject(Font);
    Shutdown();
}
