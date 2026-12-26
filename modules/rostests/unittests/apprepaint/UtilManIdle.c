/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a tick of Utility Manager only touches the list when a state changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>
#include <umandlg.h>

static LONG g_Snapshots, g_Messages;
static HWND g_List;

static HANDLE WINAPI
TestSnapshot(DWORD flags, DWORD pid)
{
    g_Snapshots++;
    return CreateToolhelp32Snapshot(flags, pid);
}

static LRESULT WINAPI
TestSendMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    g_Messages += hwnd == g_List;
    return SendMessageW(hwnd, msg, wParam, lParam);
}

#define CreateToolhelp32Snapshot TestSnapshot
#undef SendMessageW
#define SendMessageW TestSendMessage
#define DllMain UmandlgMain
#include <process.c>
#include <umandlg.c>
#undef DllMain
#undef SendMessageW
#undef CreateToolhelp32Snapshot

START_TEST(UtilManIdle)
{
    WCHAR Text[MAX_BUFFER];
    LONG Count;
    BOOL State;

    Globals.hInstance = GetModuleHandleW(NULL);
    StringCchCopyW(Globals.szRunning, _countof(Globals.szRunning), L"%s runs");
    StringCchCopyW(Globals.szNotRunning, _countof(Globals.szNotRunning), L"%s stopped");
    Globals.hMainDlg = CreateWindowExW(0, L"Static", NULL, WS_POPUP, 0, 0, 200, 200, NULL, NULL, NULL, NULL);
    g_List = CreateWindowExW(0, L"ListBox", NULL, WS_CHILD | WS_VISIBLE | LBS_HASSTRINGS, 0, 0, 200, 100,
                             Globals.hMainDlg, NULL, NULL, NULL);
    Globals.hDlgCtlStart = CreateWindowExW(0, L"Button", NULL, WS_CHILD, 0, 100, 50, 20, Globals.hMainDlg, NULL, NULL, NULL);
    Globals.hDlgCtlStop = CreateWindowExW(0, L"Button", NULL, WS_CHILD, 50, 100, 50, 20, Globals.hMainDlg, NULL, NULL, NULL);
    Globals.hListDlg = g_List;
    if (!g_List)
    {
        skip("no window\n");
        return;
    }
    InitUtilsList(TRUE);
    SendMessageW(g_List, LB_SETCURSEL, 1, 0);
    Globals.iSelectedIndex = 1;

    g_Snapshots = g_Messages = 0;
    ListBoxRefreshContents();
    ok(g_Snapshots == 1, "%ld process snapshots in a tick\n", g_Snapshots);
    ok(g_Messages == 0, "%ld list messages in a tick that changed nothing\n", g_Messages);

    State = EntriesList[0].bState;
    EntriesList[0].bState = !State;
    ListBoxRefreshContents();
    ok(EntriesList[0].bState == State, "the state was not refreshed\n");
    ok(g_Messages > 0, "the list was not refreshed\n");
    SendMessageW(g_List, LB_GETTEXT, 0, (LPARAM)Text);
    ok(!wcscmp(Text, State ? L" runs" : L" stopped"), "the item is '%S'\n", Text);
    Count = (LONG)SendMessageW(g_List, LB_GETCOUNT, 0, 0);
    ok(Count == _countof(EntriesList), "%ld items\n", Count);
    Count = (LONG)SendMessageW(g_List, LB_GETCURSEL, 0, 0);
    ok(Count == 1, "item %ld is selected\n", Count);
    DestroyWindow(Globals.hMainDlg);
}

const struct test winetest_testlist[] =
{
    { "UtilManIdle", func_UtilManIdle },
    { 0, 0 }
};
