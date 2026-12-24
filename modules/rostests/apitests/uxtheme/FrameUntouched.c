/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a window frame is only drawn when the update region reaches it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>

typedef HBITMAP (WINAPI *CREATE_COMPATIBLE_BITMAP)(HDC, int, int);

static CREATE_COMPATIBLE_BITMAP pCreateCompatibleBitmap;
static UINT Captions;

/* The caption is the only part of the frame that is drawn through a bitmap */
static HBITMAP WINAPI
HookCreateCompatibleBitmap(HDC Dc, int Width, int Height)
{
    Captions++;
    return pCreateCompatibleBitmap(Dc, Width, Height);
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

static VOID
PaintFrame(HWND Window, const RECT *Rect)
{
    HRGN Region = CreateRectRgnIndirect(Rect);

    Captions = 0;
    SendMessageW(Window, WM_NCPAINT, (WPARAM)Region, 0);
    DeleteObject(Region);
}

static COLORREF
FrameColor(HWND Window, int x, int y)
{
    HDC Dc = GetWindowDC(Window);
    COLORREF Color = GetPixel(Dc, x, y);

    ReleaseDC(Window, Dc);
    return Color;
}

START_TEST(FrameUntouched)
{
    HMODULE Uxtheme = GetModuleHandleW(L"uxtheme.dll");
    BOOL Composed = FALSE;
    HWND Window;
    RECT Client, Frame, Rect;
    COLORREF Color;
    HDC Dc;

    if (!IsThemeActive() || (SUCCEEDED(DwmIsCompositionEnabled(&Composed)) && Composed))
    {
        skip("The frame is not drawn by the theme\n");
        return;
    }
    pCreateCompatibleBitmap = (CREATE_COMPATIBLE_BITMAP)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "CreateCompatibleBitmap");
    if (!PatchImport(Uxtheme, pCreateCompatibleBitmap, HookCreateCompatibleBitmap))
    {
        skip("The painted captions cannot be counted\n");
        return;
    }

    Window = CreateWindowExW(WS_EX_TOPMOST, L"Static", L"Frame title", WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_VSCROLL,
                             0, 0, 400, 160, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window)
    {
        RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        GetWindowRect(Window, &Frame);
        GetClientRect(Window, &Client);
        MapWindowPoints(Window, NULL, (POINT *)&Client, 2);
        Color = FrameColor(Window, (Frame.right - Frame.left) / 2, 0);

        PaintFrame(Window, &Frame);
        ok(Captions == 1, "The whole frame painted %u captions\n", Captions);
        PaintFrame(Window, &Client);
        ok(Captions == 0, "The client area painted %u captions\n", Captions);
        SetRect(&Rect, Client.left + 5, Client.top + 5, Client.left + 25, Client.top + 25);
        PaintFrame(Window, &Rect);
        ok(Captions == 0, "A part of the client area painted %u captions\n", Captions);

        /* A region over both still draws the frame */
        Dc = GetWindowDC(Window);
        SetRect(&Rect, 0, 0, Frame.right - Frame.left, 2);
        FillRect(Dc, &Rect, GetStockObject(BLACK_BRUSH));
        ReleaseDC(Window, Dc);
        SetRect(&Rect, Client.left, Frame.top, Client.right, Client.bottom);
        PaintFrame(Window, &Rect);
        ok(Captions == 1, "The caption and the client area painted %u captions\n", Captions);
        ok(FrameColor(Window, (Frame.right - Frame.left) / 2, 0) == Color, "The caption was not drawn again\n");
        DestroyWindow(Window);
    }
    PatchImport(Uxtheme, HookCreateCompatibleBitmap, pCreateCompatibleBitmap);
}
