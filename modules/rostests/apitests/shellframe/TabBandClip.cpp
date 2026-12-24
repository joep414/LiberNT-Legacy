/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a tab band only draws the tabs inside its update region
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellframe.h"
#include <apitest.h>

using namespace ShellFrame;

#define BAND_WIDTH 900
#define BAND_HEIGHT 40
#define STRIP 7

typedef int (WINAPI *DRAW_STRING)(PVOID, PCWSTR, INT, PVOID, PVOID, PVOID, PVOID);
typedef int (WINAPI *CREATE_FONT)(HDC, const LOGFONTW *, PVOID *);

static DRAW_STRING g_DrawString;
static CREATE_FONT g_CreateFont;
static LONG g_Strings, g_Fonts;

class ClipHost : public TabBandHost
{
public:
    void OnTabSelect(int) override {}
    void OnTabClose(int) override {}
    void OnTabMove(int, int) override {}
    void OnTabMenu(int, POINT) override {}
    void OnNewTab() override {}
};

static int WINAPI
HookDrawString(PVOID Graphics, PCWSTR Text, INT Length, PVOID Font, PVOID Rect, PVOID Format, PVOID Brush)
{
    InterlockedIncrement(&g_Strings);
    return g_DrawString(Graphics, Text, Length, Font, Rect, Format, Brush);
}

static int WINAPI
HookCreateFont(HDC Dc, const LOGFONTW *LogFont, PVOID *Font)
{
    InterlockedIncrement(&g_Fonts);
    return g_CreateFont(Dc, LogFont, Font);
}

static UINT
PatchImport(PVOID Old, PVOID New)
{
    PBYTE Base = (PBYTE)GetModuleHandleW(NULL);
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    UINT Count = 0;

    for (PIMAGE_IMPORT_DESCRIPTOR Import = (PIMAGE_IMPORT_DESCRIPTOR)(Base + Directory->VirtualAddress); Import->Name; Import++)
    {
        for (PVOID *Thunk = (PVOID *)(Base + Import->FirstThunk); *Thunk; Thunk++)
        {
            DWORD Protection;

            if (*Thunk != Old || !VirtualProtect(Thunk, sizeof(*Thunk), PAGE_READWRITE, &Protection))
                continue;
            *Thunk = New;
            VirtualProtect(Thunk, sizeof(*Thunk), Protection, &Protection);
            Count++;
        }
    }
    return Count;
}

static void
Capture(HWND Window, ULONG *Pixels)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), BAND_WIDTH, -BAND_HEIGHT, 1, 32, BI_RGB } };
    PVOID Bits = NULL;
    HDC Dc = GetDC(Window), Memory = CreateCompatibleDC(Dc);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);

    ok(BitBlt(Memory, 0, 0, BAND_WIDTH, BAND_HEIGHT, Dc, 0, 0, SRCCOPY), "BitBlt failed\n");
    GdiFlush();
    CopyMemory(Pixels, Bits, BAND_WIDTH * BAND_HEIGHT * sizeof(ULONG));
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(Window, Dc);
}

static void
Repaint(HWND Window, int Left, int Right)
{
    RECT Rect = { Left, 0, Right, BAND_HEIGHT };
    HBRUSH Brush = CreateSolidBrush(RGB(255, 0, 255));
    HDC Dc = GetDC(Window);

    FillRect(Dc, &Rect, Brush);
    ReleaseDC(Window, Dc);
    DeleteObject(Brush);
    g_Strings = g_Fonts = 0;
    InvalidateRect(Window, &Rect, FALSE);
    UpdateWindow(Window);
}

static void
TestStrips(HWND Window, const char *State)
{
    static ULONG Whole[BAND_WIDTH * BAND_HEIGHT], Strips[BAND_WIDTH * BAND_HEIGHT];
    int Different = 0, First = -1, Colors = 0;

    Repaint(Window, 0, BAND_WIDTH);
    ok(g_Strings == 3, "%s: the whole band drew %ld titles\n", State, g_Strings);
    Capture(Window, Whole);
    for (int x = 0; x < BAND_WIDTH; x += STRIP)
        Repaint(Window, x, min(x + STRIP, BAND_WIDTH));
    Capture(Window, Strips);
    for (int i = 0; i < BAND_WIDTH * BAND_HEIGHT; i++)
    {
        Colors += Whole[i] != Whole[0];
        if ((Whole[i] ^ Strips[i]) & 0xFFFFFF)
        {
            Different++;
            if (First < 0)
                First = i;
        }
    }
    ok(Colors != 0, "%s: the band is empty\n", State);
    ok(Different == 0, "%s: %d pixels differ when the band is painted in strips, first at %d,%d\n",
       State, Different, First % BAND_WIDTH, First / BAND_WIDTH);
}

START_TEST(TabBandClip)
{
    static const TabBandItem Tabs[] = { { L"First tab", -1, FALSE }, { L"Second tab", -1, TRUE }, { L"Third tab", -1, FALSE } };
    ULONG_PTR Token;
    Gdiplus::GdiplusStartupInput Input;
    HMODULE Gdiplus;
    ClipHost Host;
    HWND Parent, Window;

    Gdiplus::GdiplusStartup(&Token, &Input, NULL);
    Gdiplus = GetModuleHandleW(L"gdiplus.dll");
    g_DrawString = (DRAW_STRING)GetProcAddress(Gdiplus, "GdipDrawString");
    g_CreateFont = (CREATE_FONT)GetProcAddress(Gdiplus, "GdipCreateFontFromLogfontW");
    ok(PatchImport((PVOID)g_DrawString, (PVOID)HookDrawString) == 1, "The titles cannot be counted\n");
    ok(PatchImport((PVOID)g_CreateFont, (PVOID)HookCreateFont) == 1, "The fonts cannot be counted\n");

    Parent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"Static", NULL, WS_POPUP | WS_VISIBLE,
                             0, 0, BAND_WIDTH, BAND_HEIGHT, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    {
        TabBand Band;

        ok(Band.Create(Parent, &Host, NULL, L"LiberNTTabBandClipTest"), "The band was not created\n");
        Window = Band.Window();
        Band.SetOpaque(RGB(0x20, 0x20, 0x20), RGB(0x38, 0x38, 0x38));
        Band.SetMenuButton(TRUE);
        Band.SetTabs(Tabs, _countof(Tabs), 1);
        SetWindowPos(Window, HWND_TOP, 0, 0, BAND_WIDTH, BAND_HEIGHT, SWP_SHOWWINDOW);
        UpdateWindow(Window);

        TestStrips(Window, "idle");
        Repaint(Window, BAND_WIDTH - STRIP, BAND_WIDTH);
        ok(g_Strings == 0, "A strip beside the tabs drew %ld titles\n", g_Strings);
        ok(g_Fonts == 0, "A strip beside the tabs created %ld fonts\n", g_Fonts);
        Repaint(Window, 100, 100 + STRIP);
        ok(g_Strings == 1, "A strip of the first tab drew %ld titles\n", g_Strings);

        SendMessageW(Window, WM_MOUSEMOVE, 0, MAKELPARAM(60, BAND_HEIGHT / 2));
        TestStrips(Window, "hot");
        DestroyWindow(Window);
    }
    DestroyWindow(Parent);
    PatchImport((PVOID)HookDrawString, (PVOID)g_DrawString);
    PatchImport((PVOID)HookCreateFont, (PVOID)g_CreateFont);
    Gdiplus::GdiplusShutdown(Token);
}
