/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a frame change which leaves the client area as it is does not erase what it shows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define FCP_CLASS L"FrameChangePaint"
#define FCP_RED RGB(255, 0, 0)
#define FCP_FLAGS (SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE)

static HWND Watched;
static LONG FramePaints, Erases, Paints;

static LRESULT CALLBACK
FrameChangeProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PAINTSTRUCT Paint;
    HBRUSH Brush;
    RECT Client;

    if (Window == Watched)
    {
        FramePaints += Message == WM_NCPAINT;
        Erases += Message == WM_ERASEBKGND;
        Paints += Message == WM_PAINT;
    }
    if (Message == WM_PAINT)
    {
        Brush = CreateSolidBrush(FCP_RED);
        BeginPaint(Window, &Paint);
        GetClientRect(Window, &Client);
        FillRect(Paint.hdc, &Client, Brush);
        EndPaint(Window, &Paint);
        DeleteObject(Brush);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID
Pump(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static COLORREF
ClientPixel(
    _In_ HWND Window)
{
    COLORREF Color;
    POINT Point = { 12, 60 };
    HDC Screen = GetDC(NULL);

    ClientToScreen(Window, &Point);
    Color = GetPixel(Screen, Point.x, Point.y);
    ReleaseDC(NULL, Screen);
    return Color;
}

static VOID
TestFrameChange(
    _In_ DWORD Style,
    _In_ BOOL ChangeChild,
    _In_ PCSTR Name)
{
    HWND Window, Child;
    COLORREF Color;
    BOOL Result;
    ULONG i;

    Watched = NULL;
    Window = CreateWindowExW(WS_EX_TOPMOST, FCP_CLASS, L"", Style | WS_VISIBLE, 60, 60, 300, 240, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    Child = CreateWindowExW(0, FCP_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_BORDER, 100, 20, 80, 60, Window, NULL,
                            GetModuleHandleW(NULL), NULL);
    ok(Window != NULL && Child != NULL, "%s: no windows, error %lu\n", Name, GetLastError());
    if (Window == NULL || Child == NULL)
    {
        DestroyWindow(Window);
        return;
    }
    Pump();
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    Pump();
    Color = ClientPixel(Window);
    ok(Color == FCP_RED, "%s: the window shows %06lx before the change\n", Name, Color);

    Watched = Window;
    for (i = 0; i < 3; i++)
    {
        FramePaints = Erases = Paints = 0;
        Result = SetWindowPos(ChangeChild ? Child : Window, NULL, 0, 0, 0, 0, FCP_FLAGS);
        ok(Result, "%s: SetWindowPos failed, error %lu\n", Name, GetLastError());
        Color = ClientPixel(Window);
        ok(Color == FCP_RED, "%s: the window shows %06lx after the change\n", Name, Color);
        Pump();
        Color = ClientPixel(Window);
        ok(Color == FCP_RED, "%s: the window shows %06lx in the end\n", Name, Color);
        ok(Erases <= Paints, "%s: %ld erases for %ld paints\n", Name, Erases, Paints);
        if (!ChangeChild)
            ok(FramePaints > 0, "%s: the frame was not painted\n", Name);
    }
    Watched = NULL;
    DestroyWindow(Window);
    Pump();
}

START_TEST(FrameChangePaint)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = FrameChangeProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = FCP_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    TestFrameChange(WS_OVERLAPPEDWINDOW, FALSE, "overlapped");
    TestFrameChange(WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, FALSE, "overlapped, clips children");
    TestFrameChange(WS_POPUP | WS_CAPTION, FALSE, "popup");
    TestFrameChange(WS_OVERLAPPEDWINDOW, TRUE, "child of overlapped");

    UnregisterClassW(FCP_CLASS, GetModuleHandleW(NULL));
}
