/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a window frame only draws the parts inside its update region
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <vssym32.h>

#define FRAME_WIDTH 400
#define FRAME_HEIGHT 160
#define STRIP 5

typedef BOOL (WINAPI *BIT_BLT)(HDC, int, int, int, int, HDC, int, int, DWORD);
typedef BOOL (WINAPI *MASK_BLT)(HDC, int, int, int, int, HDC, int, int, HBITMAP, int, int, DWORD);
typedef BOOL (WINAPI *STRETCH_BLT)(HDC, int, int, int, int, HDC, int, int, int, int, DWORD);
typedef BOOL (WINAPI *ALPHA_BLEND)(HDC, int, int, int, int, HDC, int, int, int, int, BLENDFUNCTION);

static BIT_BLT pBitBlt;
static MASK_BLT pMaskBlt;
static STRETCH_BLT pStretchBlt;
static ALPHA_BLEND pAlphaBlend;
static UINT Draws, WideDraws;

static VOID
CountDraw(HDC Dc, int Left, int Top, int Width, int Height)
{
    RECT Rect, Clip, Shown;

    SetRect(&Rect, Left, Top, Left + Width, Top + Height);
    Draws++;
    if (GetClipBox(Dc, &Clip) != ERROR && IntersectRect(&Shown, &Rect, &Clip) && Shown.right - Shown.left > STRIP)
        WideDraws++;
}

static BOOL WINAPI
HookBitBlt(HDC Dc, int Left, int Top, int Width, int Height, HDC Source, int x, int y, DWORD Rop)
{
    CountDraw(Dc, Left, Top, Width, Height);
    return pBitBlt(Dc, Left, Top, Width, Height, Source, x, y, Rop);
}

static BOOL WINAPI
HookMaskBlt(HDC Dc, int Left, int Top, int Width, int Height, HDC Source, int x, int y, HBITMAP Mask, int mx, int my, DWORD Rop)
{
    CountDraw(Dc, Left, Top, Width, Height);
    return pMaskBlt(Dc, Left, Top, Width, Height, Source, x, y, Mask, mx, my, Rop);
}

static BOOL WINAPI
HookStretchBlt(HDC Dc, int Left, int Top, int Width, int Height, HDC Source, int x, int y, int cx, int cy, DWORD Rop)
{
    CountDraw(Dc, Left, Top, Width, Height);
    return pStretchBlt(Dc, Left, Top, Width, Height, Source, x, y, cx, cy, Rop);
}

static BOOL WINAPI
HookAlphaBlend(HDC Dc, int Left, int Top, int Width, int Height, HDC Source, int x, int y, int cx, int cy, BLENDFUNCTION Function)
{
    CountDraw(Dc, Left, Top, Width, Height);
    return pAlphaBlend(Dc, Left, Top, Width, Height, Source, x, y, cx, cy, Function);
}

static UINT
PatchImport(HMODULE Module, PVOID Old, PVOID New)
{
    PBYTE Base = (PBYTE)Module;
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PIMAGE_IMPORT_DESCRIPTOR Import;
    PVOID *Thunk;
    DWORD Protection;
    UINT Count = 0;

    for (Import = (PIMAGE_IMPORT_DESCRIPTOR)(Base + Directory->VirtualAddress); Import->Name; Import++)
    {
        for (Thunk = (PVOID *)(Base + Import->FirstThunk); *Thunk; Thunk++)
        {
            if (*Thunk != Old || !VirtualProtect(Thunk, sizeof(*Thunk), PAGE_READWRITE, &Protection))
                continue;
            *Thunk = New;
            VirtualProtect(Thunk, sizeof(*Thunk), Protection, &Protection);
            Count++;
        }
    }
    return Count;
}

static UINT
PatchDraws(HMODULE Module, BOOL Restore)
{
    PVOID Pairs[][2] =
    {
        { pBitBlt, HookBitBlt }, { pMaskBlt, HookMaskBlt }, { pStretchBlt, HookStretchBlt }, { pAlphaBlend, HookAlphaBlend },
    };
    UINT i, Count = 0;

    for (i = 0; i < ARRAYSIZE(Pairs); i++)
        Count += PatchImport(Module, Pairs[i][Restore ? 1 : 0], Pairs[i][Restore ? 0 : 1]);
    return Count;
}

static VOID
Capture(HWND Window, ULONG *Pixels)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), FRAME_WIDTH, -FRAME_HEIGHT, 1, 32, BI_RGB } };
    PVOID Bits = NULL;
    HDC Dc = GetWindowDC(Window), Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);

    SetLayout(Memory, GetLayout(Dc));
    ok(BitBlt(Memory, 0, 0, FRAME_WIDTH, FRAME_HEIGHT, Dc, 0, 0, SRCCOPY), "BitBlt failed\n");
    GdiFlush();
    CopyMemory(Pixels, Bits, FRAME_WIDTH * FRAME_HEIGHT * sizeof(ULONG));
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(Window, Dc);
}

static VOID
RepaintFrame(HWND Window, int Left, int Width)
{
    RECT Rect;
    HRGN Region;
    HBRUSH Brush = CreateSolidBrush(RGB(255, 0, 255));
    HDC Dc;

    GetWindowRect(Window, &Rect);
    Region = CreateRectRgn(Rect.left + Left, Rect.top, Rect.left + Left + Width, Rect.bottom);
    Dc = GetDCEx(Window, Region, DCX_WINDOW | DCX_INTERSECTRGN);
    OffsetRect(&Rect, -Rect.left, -Rect.top);
    FillRect(Dc, &Rect, Brush);
    ReleaseDC(Window, Dc);
    DeleteObject(Brush);

    GetWindowRect(Window, &Rect);
    Region = CreateRectRgn(Rect.left + Left, Rect.top, Rect.left + Left + Width, Rect.bottom);
    Draws = WideDraws = 0;
    SendMessageW(Window, WM_NCPAINT, (WPARAM)Region, 0);
    GdiFlush();
    DeleteObject(Region);
}

static VOID
TestFrame(DWORD ExStyle, const char *Name)
{
    static ULONG Whole[FRAME_WIDTH * FRAME_HEIGHT], Strips[FRAME_WIDTH * FRAME_HEIGHT];
    HWND Window;
    RECT Client;
    int x, i, Different = 0, First = -1;
    UINT WholeDraws;

    Window = CreateWindowExW(WS_EX_TOPMOST | ExStyle, L"Static", L"Frame title", WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_VSCROLL,
                             0, 0, FRAME_WIDTH, FRAME_HEIGHT, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);

    GetClientRect(Window, &Client);
    MapWindowPoints(Window, NULL, (POINT *)&Client, 2);
    RepaintFrame(Window, 0, FRAME_WIDTH);
    WholeDraws = Draws;
    ok(WholeDraws != 0, "%s: no part of the whole frame was counted\n", Name);
    Capture(Window, Whole);
    for (x = 0; x < FRAME_WIDTH; x += STRIP)
    {
        RepaintFrame(Window, x, STRIP);
        ok(WideDraws == 0, "%s: the strip at %d drew %u of %u parts wider than itself\n", Name, x, WideDraws, Draws);
        if (x >= FRAME_WIDTH / 2 - 20 && x < FRAME_WIDTH / 2 + 20)
            ok(Draws < WholeDraws, "%s: the strip at %d drew %u parts, the whole frame %u\n", Name, x, Draws, WholeDraws);
    }
    Capture(Window, Strips);
    for (i = 0; i < FRAME_WIDTH * FRAME_HEIGHT; i++)
    {
        POINT Point = { i % FRAME_WIDTH, i / FRAME_WIDTH };

        if (PtInRect(&Client, Point) || !((Whole[i] ^ Strips[i]) & 0xFFFFFF))
            continue;
        if (!Different++)
            First = i;
    }
    ok(Different == 0, "%s: %d pixels differ when the frame is painted in strips, first at %d,%d\n",
       Name, Different, First % FRAME_WIDTH, First / FRAME_WIDTH);
    DestroyWindow(Window);
}

START_TEST(FrameClip)
{
    HMODULE Gdi32 = GetModuleHandleW(L"gdi32.dll"), Renderer;
    BOOL Composed = FALSE;

    if (!IsThemeActive() || (SUCCEEDED(DwmIsCompositionEnabled(&Composed)) && Composed))
    {
        skip("The frame is not drawn by the theme\n");
        return;
    }
    Renderer = GetModuleHandleW(L"lnttheme.dll");
    if (!Renderer)
    {
        skip("There is no theme renderer to watch\n");
        return;
    }
    pBitBlt = (BIT_BLT)GetProcAddress(Gdi32, "BitBlt");
    pMaskBlt = (MASK_BLT)GetProcAddress(Gdi32, "MaskBlt");
    pStretchBlt = (STRETCH_BLT)GetProcAddress(Gdi32, "StretchBlt");
    pAlphaBlend = (ALPHA_BLEND)GetProcAddress(Gdi32, "GdiAlphaBlend");
    ok(PatchDraws(Renderer, FALSE) != 0, "The parts of the frame cannot be counted\n");
    TestFrame(0, "left to right");
    TestFrame(WS_EX_LAYOUTRTL, "right to left");
    PatchDraws(Renderer, TRUE);
}
