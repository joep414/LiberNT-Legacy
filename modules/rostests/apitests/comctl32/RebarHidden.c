/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A rebar control does not show itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

static void CheckStyle(HWND Rebar, BOOL Visible, LPCSTR When)
{
    LONG Style = GetWindowLongW(Rebar, GWL_STYLE);

    ok(!!(Style & WS_VISIBLE) == Visible, "%s: style %08lx\n", When, Style);
}

static void TestRebar(HWND Parent, DWORD Style)
{
    BOOL Visible = (Style & WS_VISIBLE) != 0;
    REBARBANDINFOW Band = { REBARBANDINFOW_V3_SIZE };
    HWND Rebar, Child;

    winetest_push_context("style %08lx", Style);
    Rebar = CreateWindowExW(WS_EX_TOOLWINDOW, REBARCLASSNAMEW, NULL, Style, 0, 0, 0, 0, Parent, (HMENU)1, NULL, NULL);
    ok(Rebar != NULL, "error %lu\n", GetLastError());
    CheckStyle(Rebar, Visible, "created");

    Child = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD, 0, 0, 50, 20, Rebar, NULL, NULL, NULL);
    Band.fMask = RBBIM_CHILD | RBBIM_CHILDSIZE;
    Band.hwndChild = Child;
    Band.cxMinChild = 50;
    Band.cyMinChild = 22;
    ok(SendMessageW(Rebar, RB_INSERTBANDW, -1, (LPARAM)&Band), "no band\n");
    CheckStyle(Rebar, Visible, "band added");
    CheckStyle(Child, TRUE, "child");
    ok_int(SendMessageW(Rebar, RB_GETBARHEIGHT, 0, 0), 22);

    SendMessageW(Rebar, WM_SIZE, 0, 0);
    CheckStyle(Rebar, Visible, "sized");
    ShowWindow(Rebar, SW_SHOW);
    CheckStyle(Rebar, TRUE, "shown");
    ShowWindow(Rebar, SW_HIDE);
    SendMessageW(Rebar, WM_SIZE, 0, 0);
    CheckStyle(Rebar, FALSE, "hidden");
    DestroyWindow(Rebar);
    winetest_pop_context();
}

START_TEST(RebarHidden)
{
    INITCOMMONCONTROLSEX Classes = { sizeof(Classes), ICC_COOL_CLASSES };
    HWND Parent;

    InitCommonControlsEx(&Classes);
    Parent = CreateWindowExW(0, WC_STATICW, NULL, WS_POPUP, 0, 0, 300, 200, NULL, NULL, NULL, NULL);
    TestRebar(Parent, WS_CHILD | WS_CLIPSIBLINGS);
    TestRebar(Parent, WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE);
    TestRebar(Parent, WS_CHILD | WS_CLIPSIBLINGS | CCS_NOPARENTALIGN | CCS_NODIVIDER | RBS_VARHEIGHT | RBS_BANDBORDERS);
    DestroyWindow(Parent);
}
