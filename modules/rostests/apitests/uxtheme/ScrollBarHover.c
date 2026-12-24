/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a themed scroll bar lights up under the pointer after another part of the frame was painted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>

static COLORREF
ThumbColor(HWND Window, const POINT *Thumb)
{
    HDC hdc = GetWindowDC(Window);
    RECT Frame;
    COLORREF Color;

    GetWindowRect(Window, &Frame);
    Color = GetPixel(hdc, Thumb->x - Frame.left, Thumb->y - Frame.top);
    ReleaseDC(Window, hdc);
    return Color;
}

static void
CheckHover(HWND Window, const POINT *Thumb, const char *Name)
{
    COLORREF Rest, Hot;

    Rest = ThumbColor(Window, Thumb);
    ok(Rest != CLR_INVALID, "%s: the thumb is not visible\n", Name);
    SendMessageW(Window, WM_NCMOUSEMOVE, HTVSCROLL, MAKELPARAM(Thumb->x, Thumb->y));
    Hot = ThumbColor(Window, Thumb);
    ok(Hot != Rest, "%s: the thumb stays 0x%06lx under the pointer\n", Name, Rest);
    SendMessageW(Window, WM_NCMOUSELEAVE, 0, 0);
    ok(ThumbColor(Window, Thumb) == Rest, "%s: the thumb does not return to 0x%06lx\n", Name, Rest);
}

START_TEST(ScrollBarHover)
{
    WNDCLASSW Class = { 0 };
    SCROLLINFO Info = { sizeof(Info), SIF_RANGE | SIF_PAGE | SIF_POS, 0, 99, 50, 0 };
    SCROLLBARINFO Bar = { sizeof(Bar) };
    RECT Corner = { 0, 0, 4, 4 };
    POINT Thumb;
    HWND Window;

    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }

    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = DefWindowProcW;
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"ScrollBarHoverWindow";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_POPUP | WS_BORDER | WS_VSCROLL | WS_VISIBLE,
                             60, 60, 300, 240, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    SetScrollInfo(Window, SB_VERT, &Info, FALSE);
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_UPDATENOW);
    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Bar), "GetScrollBarInfo failed, error %lu\n", GetLastError());
    Thumb.x = (Bar.rcScrollBar.left + Bar.rcScrollBar.right) / 2;
    Thumb.y = Bar.rcScrollBar.top + (Bar.xyThumbTop + Bar.xyThumbBottom) / 2;

    CheckHover(Window, &Thumb, "whole frame painted");
    RedrawWindow(Window, &Corner, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
    CheckHover(Window, &Thumb, "corner of the frame painted");

    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
