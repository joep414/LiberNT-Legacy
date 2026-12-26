/*
 * PROJECT:     LiberNT User Manager Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Users and groups view for the management console
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usrmgr.h"
#include <wchar.h>
#include <stdlib.h>
#include <libernt/mmcview.h>

#define VIEW_CLASS   L"LocalUsersView"
#define IDC_VIEW_TAB 1
#define PAGE_COUNT   2

typedef struct _PAGE_INFO
{
    WORD idDialog;
    WORD idList;
    DLGPROC DlgProc;
} PAGE_INFO;

static const PAGE_INFO PageInfo[PAGE_COUNT] =
{
    { IDD_USERS, IDC_USERS_LIST, UsersPageProc },
    { IDD_GROUPS, IDC_GROUPS_LIST, GroupsPageProc }
};

static HWND hTab;
static HWND hPages[PAGE_COUNT];

static VOID
GetChildRect(HWND hPage, HWND hChild, RECT *Rect)
{
    GetWindowRect(hChild, Rect);
    MapWindowPoints(NULL, hPage, (POINT *)Rect, 2);
}

static VOID
ResizePage(HWND hPage, INT idList, const RECT *Page)
{
    HWND hList = GetDlgItem(hPage, idList);
    HWND hChild;
    RECT Rect, List;
    INT Bottom = 0, dx, dy;

    GetChildRect(hPage, hList, &List);
    for (hChild = GetWindow(hPage, GW_CHILD); hChild; hChild = GetWindow(hChild, GW_HWNDNEXT))
    {
        if (!(GetWindowLongPtrW(hChild, GWL_STYLE) & WS_VISIBLE))
            continue;
        GetChildRect(hPage, hChild, &Rect);
        Bottom = max(Bottom, Rect.bottom);
    }

    dx = max((Page->right - Page->left) - List.left - List.right, List.left - List.right);
    dy = max((Page->bottom - Page->top) - List.top - Bottom, List.top - List.bottom);

    SetWindowPos(hPage, NULL, Page->left, Page->top, Page->right - Page->left, Page->bottom - Page->top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(hList, NULL, 0, 0, List.right - List.left + dx, List.bottom - List.top + dy,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

    for (hChild = GetWindow(hPage, GW_CHILD); hChild; hChild = GetWindow(hChild, GW_HWNDNEXT))
    {
        if (hChild == hList)
            continue;
        GetChildRect(hPage, hChild, &Rect);
        SetWindowPos(hChild, NULL,
                     Rect.left + (GetDlgCtrlID(hChild) == IDC_USERS_STARTUP_REQUIRE ? 0 : dx), Rect.top + dy, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    InvalidateRect(hPage, NULL, TRUE);
}

static VOID
ResizeView(HWND hwnd)
{
    RECT Rect;
    INT i;

    GetClientRect(hwnd, &Rect);
    if (IsRectEmpty(&Rect))
        return;

    MoveWindow(hTab, 0, 0, Rect.right, Rect.bottom, TRUE);
    TabCtrl_AdjustRect(hTab, FALSE, &Rect);
    if (IsRectEmpty(&Rect))
        return;

    for (i = 0; i < PAGE_COUNT; i++)
        ResizePage(hPages[i], PageInfo[i].idList, &Rect);
}

static VOID
ShowSelectedPage(VOID)
{
    INT Selected = TabCtrl_GetCurSel(hTab);
    INT i;

    for (i = 0; i < PAGE_COUNT; i++)
        ShowWindow(hPages[i], i == Selected ? SW_SHOW : SW_HIDE);
}

static BOOL
CreatePages(HWND hwnd)
{
    WCHAR szTitle[64];
    TCITEMW Item;
    INT i;

    hTab = CreateWindowExW(0, WC_TABCONTROLW, NULL, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP,
                           0, 0, 0, 0, hwnd, (HMENU)IDC_VIEW_TAB, hApplet, NULL);
    if (!hTab)
        return FALSE;
    SendMessageW(hTab, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), 0);

    for (i = 0; i < PAGE_COUNT; i++)
    {
        hPages[i] = CreateDialogW(hApplet, MAKEINTRESOURCEW(PageInfo[i].idDialog), hwnd, PageInfo[i].DlgProc);
        if (!hPages[i])
            return FALSE;

        GetWindowTextW(hPages[i], szTitle, ARRAYSIZE(szTitle));
        Item.mask = TCIF_TEXT;
        Item.pszText = szTitle;
        SendMessageW(hTab, TCM_INSERTITEMW, i, (LPARAM)&Item);

        SetWindowLongPtrW(hPages[i], GWL_STYLE,
                          GetWindowLongPtrW(hPages[i], GWL_STYLE) & ~(WS_CAPTION | WS_DISABLED));
        SetWindowLongPtrW(hPages[i], GWL_EXSTYLE,
                          GetWindowLongPtrW(hPages[i], GWL_EXSTYLE) | WS_EX_CONTROLPARENT);
        SetWindowPos(hPages[i], HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }

    ShowWindow(GetDlgItem(hPages[0], IDC_USERS_RESET), SW_HIDE);
    ShowSelectedPage();
    return TRUE;
}

static LRESULT CALLBACK
ViewWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg)
    {
        case WM_CREATE:
            return CreatePages(hwnd) ? 0 : -1;

        case WM_SIZE:
            ResizeView(hwnd);
            return 0;

        case WM_SETFOCUS:
            SetFocus(GetDlgItem(hPages[TabCtrl_GetCurSel(hTab)], PageInfo[TabCtrl_GetCurSel(hTab)].idList));
            return 0;

        case WM_NOTIFY:
            if (((NMHDR *)lParam)->hwndFrom == hTab && ((NMHDR *)lParam)->code == TCN_SELCHANGE)
                ShowSelectedPage();
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }

    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

VOID WINAPI
LocalUsersW(HWND hwnd, HINSTANCE hInstance, LPWSTR lpCmdLine, INT nCmdShow)
{
    INITCOMMONCONTROLSEX Icc = { sizeof(Icc), ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES };
    WNDCLASSW wc = { 0 };
    HWND hParent, hView;
    RECT Rect;
    MSG Msg;

    UNREFERENCED_PARAMETER(hwnd);
    UNREFERENCED_PARAMETER(hInstance);
    UNREFERENCED_PARAMETER(nCmdShow);

    if (!MmcGetViewParent(lpCmdLine, &hParent) || !hParent)
        return;

    InitCommonControlsEx(&Icc);

    wc.lpfnWndProc = ViewWndProc;
    wc.hInstance = hApplet;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = VIEW_CLASS;
    if (!RegisterClassW(&wc))
        return;

    GetClientRect(hParent, &Rect);
    hView = CreateWindowExW(WS_EX_CONTROLPARENT, VIEW_CLASS, NULL,
                            WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                            0, 0, Rect.right, Rect.bottom, hParent, NULL, hApplet, NULL);
    if (!hView)
        return;

    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        if (IsDialogMessageW(hView, &Msg))
            continue;
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
}
