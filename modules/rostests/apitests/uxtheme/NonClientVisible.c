/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a themed frame reaches the screen with and without desktop composition
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>

#define BACKDROP_COLOR RGB(255, 0, 255)
#define WINDOW_WIDTH   420
#define WINDOW_HEIGHT  220
#define CORNER_MARGIN  16

static void
settle(HWND Window)
{
    MSG Message;

    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    GdiFlush();
    DwmFlush();
    DwmFlush();
}

static DWORD *
capture_screen(const RECT *Rect)
{
    LONG Width = Rect->right - Rect->left, Height = Rect->bottom - Rect->top;
    BITMAPINFO Info = {{0}};
    DWORD *Bits = NULL, *Pixels = NULL;
    HBITMAP Bitmap, Old;
    HDC Screen, Memory;

    if (Width <= 0 || Height <= 0)
        return NULL;
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Screen = GetDC(NULL);
    Memory = CreateCompatibleDC(Screen);
    Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    if (Memory && Bitmap)
    {
        Old = SelectObject(Memory, Bitmap);
        if (BitBlt(Memory, 0, 0, Width, Height, Screen, Rect->left, Rect->top, SRCCOPY))
        {
            GdiFlush();
            Pixels = HeapAlloc(GetProcessHeap(), 0, Width * Height * sizeof(DWORD));
            if (Pixels)
                CopyMemory(Pixels, Bits, Width * Height * sizeof(DWORD));
        }
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Memory)
        DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    return Pixels;
}

static void
count_pixels(const RECT *Rect, ULONG *Backdrop, ULONG *Varied)
{
    LONG Count = (Rect->right - Rect->left) * (Rect->bottom - Rect->top), i;
    DWORD *Pixels = capture_screen(Rect);

    *Backdrop = *Varied = 0;
    ok(Pixels != NULL, "cannot capture %s\n", wine_dbgstr_rect(Rect));
    if (!Pixels)
        return;
    for (i = 0; i < Count; i++)
    {
        if ((Pixels[i] & 0xFFFFFF) == BACKDROP_COLOR)
            ++*Backdrop;
        if ((Pixels[i] & 0xFFFFFF) != (Pixels[0] & 0xFFFFFF))
            ++*Varied;
    }
    HeapFree(GetProcessHeap(), 0, Pixels);
}

static BOOL
same_pixels(const RECT *Rect, const DWORD *Before)
{
    DWORD *After = capture_screen(Rect);
    BOOL Same = Before && After &&
                !memcmp(Before, After, (Rect->right - Rect->left) * (Rect->bottom - Rect->top) * sizeof(DWORD));

    ok(Before != NULL && After != NULL, "cannot capture %s\n", wine_dbgstr_rect(Rect));
    if (After)
        HeapFree(GetProcessHeap(), 0, After);
    return Same;
}

static void
check_frame(HWND Window, BOOL Composed)
{
    static const struct { UINT Child; const char *Name; } Buttons[] =
    {
        { 2, "minimize" }, { 3, "maximize" }, { 5, "close" }
    };
    TITLEBARINFOEX Info = { sizeof(Info) };
    POINT Client = { 0, 0 };
    RECT Frame, Caption, Edge;
    ULONG Backdrop, Varied;
    DWORD *Before;
    UINT i;

    settle(Window);
    ok_hex(DwmGetWindowAttribute(Window, DWMWA_EXTENDED_FRAME_BOUNDS, &Frame, sizeof(Frame)), S_OK);
    ClientToScreen(Window, &Client);
    SetRect(&Caption, Frame.left + CORNER_MARGIN, Frame.top + 2, Frame.right - CORNER_MARGIN, Client.y);
    ok(!IsRectEmpty(&Caption), "no caption band: %s\n", wine_dbgstr_rect(&Caption));

    count_pixels(&Caption, &Backdrop, &Varied);
    ok(Backdrop == 0, "%lu caption pixels show the window behind\n", Backdrop);

    SendMessageW(Window, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info);
    for (i = 0; i < ARRAYSIZE(Buttons); i++)
    {
        count_pixels(&Info.rgrect[Buttons[i].Child], &Backdrop, &Varied);
        ok(Varied != 0, "the %s button has no glyph at %s\n", Buttons[i].Name,
           wine_dbgstr_rect(&Info.rgrect[Buttons[i].Child]));
    }

    SetRect(&Edge, Frame.left, (Frame.top + Frame.bottom) / 2, Frame.left + 1, (Frame.top + Frame.bottom) / 2 + 1);
    count_pixels(&Edge, &Backdrop, &Varied);
    ok(Backdrop == 0, "the left border is not drawn\n");
    OffsetRect(&Edge, Frame.right - 1 - Edge.left, 0);
    count_pixels(&Edge, &Backdrop, &Varied);
    ok(Backdrop == 0, "the right border is not drawn\n");
    SetRect(&Edge, (Frame.left + Frame.right) / 2, Frame.bottom - 1, (Frame.left + Frame.right) / 2 + 1, Frame.bottom);
    count_pixels(&Edge, &Backdrop, &Varied);
    ok(Backdrop == 0, "the bottom border is not drawn\n");

    Caption.right = Info.rgrect[2].left;
    Before = capture_screen(&Caption);
    SetWindowTextW(Window, L"oooo");
    settle(Window);
    ok(!same_pixels(&Caption, Before), "the caption text is not drawn\n");
    if (Before)
        HeapFree(GetProcessHeap(), 0, Before);

    /* DWM fades the hot state in over time; only the window itself draws it at once */
    if (Composed)
        return;
    Before = capture_screen(&Info.rgrect[5]);
    SendMessageW(Window, WM_NCMOUSEMOVE, HTCLOSE,
                 MAKELPARAM((Info.rgrect[5].left + Info.rgrect[5].right) / 2,
                            (Info.rgrect[5].top + Info.rgrect[5].bottom) / 2));
    GdiFlush();
    ok(!same_pixels(&Info.rgrect[5], Before), "the close button does not light up under the pointer\n");
    if (Before)
        HeapFree(GetProcessHeap(), 0, Before);
}

START_TEST(NonClientVisible)
{
    WNDCLASSW Class = {0};
    HWND Backdrop, Window;
    BOOL Composed = FALSE, NoTransitions = TRUE;

    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }
    ok_hex(DwmIsCompositionEnabled(&Composed), S_OK);
    trace("desktop composition is %s\n", Composed ? "on" : "off");

    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = DefWindowProcW;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hbrBackground = CreateSolidBrush(BACKDROP_COLOR);
    Class.lpszClassName = L"NonClientVisibleBackdrop";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"NonClientVisibleWindow";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    Backdrop = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"NonClientVisibleBackdrop", L"", WS_POPUP,
                               40, 40, WINDOW_WIDTH + 80, WINDOW_HEIGHT + 80, NULL, NULL, Class.hInstance, NULL);
    Window = CreateWindowExW(WS_EX_TOPMOST, L"NonClientVisibleWindow", L"", WS_OVERLAPPEDWINDOW,
                             80, 80, WINDOW_WIDTH, WINDOW_HEIGHT, NULL, NULL, Class.hInstance, NULL);
    ok(Backdrop != NULL && Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Backdrop && Window)
    {
        DwmSetWindowAttribute(Backdrop, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransitions, sizeof(NoTransitions));
        DwmSetWindowAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransitions, sizeof(NoTransitions));
        ShowWindow(Backdrop, SW_SHOWNOACTIVATE);
        settle(Backdrop);
        ShowWindow(Window, SW_SHOW);
        SetForegroundWindow(Window);
        check_frame(Window, Composed);
    }
    if (Window)
        DestroyWindow(Window);
    if (Backdrop)
        DestroyWindow(Backdrop);
}
