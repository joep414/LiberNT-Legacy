/*
 * PROJECT:     LiberNT Management Console
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Result pane window that shows the window of a management tool
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <libernt/mmcview.h>

class CConsoleWnd;

class CViewHost :
    public CWindowImpl<CViewHost>
{
private:
    CConsoleWnd *m_Console;
    UINT m_NodeId;
    HANDLE m_hProcess;
    HWND m_hToolBar;
    HMENU m_hActionMenu;
    HMENU m_hViewMenu;

    HWND ToolWindow() { return ::GetWindow(m_hWnd, GW_CHILD); }
    VOID ResizeTool();

public:
    DECLARE_WND_CLASS_EX(MMC_VIEW_CLASS, 0, COLOR_WINDOW)

    BEGIN_MSG_MAP(CViewHost)
        MESSAGE_HANDLER(WM_NCPAINT, OnNcPaint)
        MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_PARENTNOTIFY, OnParentNotify)
        MESSAGE_HANDLER(WM_SETFOCUS, OnSetFocus)
        MESSAGE_HANDLER(MMC_VIEW_GETTOOLBAR, OnGetToolBar)
        MESSAGE_HANDLER(MMC_VIEW_SETTOOLBAR, OnSetToolBar)
        MESSAGE_HANDLER(MMC_VIEW_SETMENUS, OnSetMenus)
    END_MSG_MAP()

    CViewHost(CConsoleWnd *Console, UINT NodeId);
    ~CViewHost();

    UINT GetNodeId() { return m_NodeId; }
    HWND GetToolBar() { return m_hToolBar; }
    HMENU GetActionMenu() { return m_hActionMenu; }
    HMENU GetViewMenu() { return m_hViewMenu; }
    BOOL Launch(const CAtlString& Command);
    VOID Close();
    VOID ForwardDeviceChange(WPARAM wParam);
    VOID ForwardCommand(UINT Command);

    LRESULT OnNcPaint(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnSize(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnParentNotify(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnSetFocus(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnGetToolBar(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnSetToolBar(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnSetMenus(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
};
