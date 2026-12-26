/*
 * PROJECT:     LiberNT Management Console
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Result pane window that shows the window of a management tool
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TOOL_CLOSE_TIMEOUT 2000

CViewHost::CViewHost(CConsoleWnd *Console, UINT NodeId)
    : m_Console(Console)
    , m_NodeId(NodeId)
    , m_hProcess(NULL)
    , m_hToolBar(NULL)
    , m_hActionMenu(NULL)
    , m_hViewMenu(NULL)
{
}

CViewHost::~CViewHost()
{
    if (m_hProcess)
        CloseHandle(m_hProcess);
}

BOOL
CViewHost::Launch(const CAtlString& Command)
{
    if (m_hProcess)
    {
        if (WaitForSingleObject(m_hProcess, 0) == WAIT_TIMEOUT)
            return TRUE;

        CloseHandle(m_hProcess);
        m_hProcess = NULL;
        m_hToolBar = NULL;
        m_hActionMenu = NULL;
        m_hViewMenu = NULL;
    }

    CAtlString CommandLine;
    CommandLine.Format(L"%s " MMC_VIEW_SWITCH L"%lu", Command.GetString(), HandleToUlong(m_hWnd));

    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    BOOL bStarted = CreateProcessW(NULL, CommandLine.GetBuffer(), NULL, NULL, FALSE, 0, NULL, NULL,
                                   &StartupInfo, &ProcessInfo);
    CommandLine.ReleaseBuffer();
    if (!bStarted)
        return FALSE;

    CloseHandle(ProcessInfo.hThread);
    m_hProcess = ProcessInfo.hProcess;
    return TRUE;
}

VOID
CViewHost::Close()
{
    HWND hTool = ToolWindow();
    if (hTool)
    {
        DWORD_PTR Result;
        ::SendMessageTimeoutW(hTool, WM_CLOSE, 0, 0, SMTO_ABORTIFHUNG, TOOL_CLOSE_TIMEOUT, &Result);
    }
    DestroyWindow();
}

VOID
CViewHost::ForwardDeviceChange(WPARAM wParam)
{
    HWND hTool = ToolWindow();
    if (hTool)
        ::SendNotifyMessageW(hTool, WM_DEVICECHANGE, wParam, 0);
}

VOID
CViewHost::ForwardCommand(UINT Command)
{
    HWND hTool = ToolWindow();
    if (hTool)
        ::PostMessageW(hTool, WM_COMMAND, Command, 0);
}

VOID
CViewHost::ResizeTool()
{
    HWND hTool = ToolWindow();
    if (!hTool)
        return;

    RECT Rect;
    GetClientRect(&Rect);
    ::SetWindowPos(hTool, NULL, 0, 0, Rect.right, Rect.bottom, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

LRESULT
CViewHost::OnNcPaint(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    HTHEME hTheme = OpenThemeData(m_hWnd, L"ListView");
    if (!hTheme)
    {
        bHandled = FALSE;
        return 0;
    }

    RECT Rect;
    INT cxEdge = GetSystemMetrics(SM_CXEDGE), cyEdge = GetSystemMetrics(SM_CYEDGE);
    GetWindowRect(&Rect);
    OffsetRect(&Rect, -Rect.left, -Rect.top);

    HDC hDC = GetWindowDC();
    if (hDC)
    {
        ExcludeClipRect(hDC, cxEdge, cyEdge, Rect.right - cxEdge, Rect.bottom - cyEdge);
        DrawThemeBackground(hTheme, hDC, 0, 0, &Rect, NULL);
        ReleaseDC(hDC);
    }

    CloseThemeData(hTheme);
    return 0;
}

LRESULT
CViewHost::OnSize(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    ResizeTool();
    return 0;
}

LRESULT
CViewHost::OnParentNotify(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    if (LOWORD(wParam) == WM_CREATE)
        ResizeTool();
    return 0;
}

LRESULT
CViewHost::OnSetFocus(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    HWND hTool = ToolWindow();
    if (hTool)
        ::SetFocus(hTool);
    return 0;
}

LRESULT
CViewHost::OnGetToolBar(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    return (LRESULT)m_Console->GetMainToolBar();
}

LRESULT
CViewHost::OnSetToolBar(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    m_hToolBar = (HWND)lParam;
    m_Console->UpdateViewToolBar();
    return 0;
}

LRESULT
CViewHost::OnSetMenus(UINT nMessage, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    m_hActionMenu = (HMENU)wParam;
    m_hViewMenu = (HMENU)lParam;
    return 0;
}
