/*
 * PROJECT:     LiberNT headers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lets a management tool run as a view inside the management console
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <commctrl.h>

#define MMC_VIEW_SWITCH L"/embed:"
#define MMC_VIEW_CLASS  L"MMCViewHost"

/* Returns the toolbar window of the console */
#define MMC_VIEW_GETTOOLBAR (WM_APP + 1)
/* lParam: the toolbar of the tool, already a child of the console toolbar */
#define MMC_VIEW_SETTOOLBAR (WM_APP + 2)
/* wParam: the Action popup menu of the tool, lParam: its View popup menu. Either can be NULL.
 * The tool gets a WM_COMMAND message for a selected item. */
#define MMC_VIEW_SETMENUS   (WM_APP + 3)

/* Removes the view switch from the command line. Fails if the console window it names is gone. */
static inline BOOL
MmcGetViewParent(_Inout_ PWSTR CommandLine, _Out_ HWND *Parent)
{
    PWSTR Switch = wcsstr(CommandLine, MMC_VIEW_SWITCH);
    PWSTR End;

    *Parent = NULL;
    if (!Switch)
        return TRUE;

    *Parent = (HWND)ULongToHandle(wcstoul(Switch + ARRAYSIZE(MMC_VIEW_SWITCH) - 1, &End, 10));
    while (Switch < End)
        *Switch++ = L' ';

    return IsWindow(*Parent);
}

/* Moves the toolbar of a tool into the toolbar of the console. The tool still gets its notifications. */
static inline BOOL
MmcShareToolbar(_In_ HWND View, _In_ HWND Toolbar)
{
    HWND ConsoleToolbar = (HWND)SendMessageW(View, MMC_VIEW_GETTOOLBAR, 0, 0);
    LONG_PTR Style = GetWindowLongPtrW(Toolbar, GWL_STYLE);

    if (!ConsoleToolbar)
        return FALSE;

    ShowWindow(Toolbar, SW_HIDE);
    Style &= ~(LONG_PTR)(WS_VISIBLE | TBSTYLE_WRAPABLE);
    SetWindowLongPtrW(Toolbar, GWL_STYLE, Style | WS_CLIPSIBLINGS | CCS_NORESIZE | CCS_NOPARENTALIGN | CCS_NODIVIDER);
    if (!SetParent(Toolbar, ConsoleToolbar))
        return FALSE;

    SendMessageW(View, MMC_VIEW_SETTOOLBAR, 0, (LPARAM)Toolbar);
    return TRUE;
}
