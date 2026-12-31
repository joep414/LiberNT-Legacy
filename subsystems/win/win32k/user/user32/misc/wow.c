/*
 * PROJECT:     LiberNT user32.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lets the 16-bit user.exe handle 16-bit messages of the standard controls
 * COPYRIGHT:   Copyright 2026 The LiberNT Project
 */

#include <user32.h>

PVOID DIALOG_get_info(HWND hWnd, BOOL create);
INT DIALOG_DoDialogBox(HWND hwnd, HWND owner);
void WINAPI CalcChildScroll(HWND hwnd, INT scroll);
LRESULT WINAPI ScrollBarWndProc_common(WNDPROC DefWindowProc, HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam, BOOL unicode);

static LRESULT WINAPI
WowScrollBarProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam, BOOL Unicode)
{
    return ScrollBarWndProc_common(Unicode ? DefWindowProcW : DefWindowProcA, Wnd, Msg, wParam, lParam, Unicode);
}

WOW_HANDLERS16 WowHandlers =
{
    ButtonWndProc_common,
    ComboWndProc_common,
    EditWndProc_common,
    ListBoxWndProc_common,
    MDIClientWndProc_common,
    WowScrollBarProc,
    StaticWndProc_common
};

/* Returns the full handle of a window from its low word */
static HWND WINAPI
WowGetWindowHandle(HWND hWnd)
{
    PWND Window = ValidateHandleNoErr(hWnd, TYPE_WINDOW);

    return Window ? UserHMGetHandle(Window) : hWnd;
}

static PVOID WINAPI
WowGetDialogInfo(HWND hWnd, BOOL Create)
{
    return DIALOG_get_info(hWnd, Create);
}

static INT WINAPI
WowDialogBoxLoop(HWND hWnd, HWND hWndOwner)
{
    return DIALOG_DoDialogBox(hWnd, hWndOwner);
}

/*
 * @implemented
 */
VOID WINAPI
UserRegisterWowHandlers(const WOW_HANDLERS16 *New, WOW_HANDLERS32 *Original)
{
    Original->Controls = WowHandlers;
    Original->GetWindowHandle = WowGetWindowHandle;
    Original->GetDialogInfo = WowGetDialogInfo;
    Original->DialogBoxLoop = WowDialogBoxLoop;
    Original->CalcChildScroll = CalcChildScroll;
    WowHandlers = *New;
}
