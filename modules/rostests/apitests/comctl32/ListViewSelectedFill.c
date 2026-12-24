/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a selected item is highlighted when the text background is transparent
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

#define BACKGROUND RGB(1, 2, 3)

/* The share of the label, up to the end of its text except in the icon view, that does not show the background of the list view, in percent */
static int LabelFill(HWND List, int Index, const char *Text)
{
    RECT Label = { LVIR_LABEL };
    int x, y, Filled = 0, Total = 0;
    HDC hdc;

    ok(SendMessageA(List, LVM_GETITEMRECT, Index, (LPARAM)&Label), "No label rectangle\n");
    if ((GetWindowLongA(List, GWL_STYLE) & LVS_TYPEMASK) != LVS_ICON)
        Label.right = min(Label.right, Label.left + SendMessageA(List, LVM_GETSTRINGWIDTHA, 0, (LPARAM)Text));
    InflateRect(&Label, -2, -2);
    hdc = GetDC(List);
    for (y = Label.top; y < Label.bottom; y++)
    {
        for (x = Label.left; x < Label.right; x++, Total++)
            Filled += GetPixel(hdc, x, y) != BACKGROUND;
    }
    ReleaseDC(List, hdc);
    ok(Total != 0, "The label is empty\n");
    return Total ? Filled * 100 / Total : 0;
}

static void TestView(DWORD Style, COLORREF TextBack)
{
    HWND Parent, List;
    LVCOLUMNA Column = { LVCF_WIDTH };
    LVITEMA Item = { LVIF_TEXT };
    char Text[] = "i i i i i i";
    int i, Fill;

    winetest_push_context("style 0x%lx, text background 0x%lx", Style, TextBack);
    Parent = CreateWindowExA(WS_EX_TOPMOST, "Static", "", WS_POPUP | WS_VISIBLE, 10, 10, 300, 200, NULL, NULL, NULL, NULL);
    List = CreateWindowExA(0, WC_LISTVIEWA, "", WS_CHILD | WS_VISIBLE | LVS_NOCOLUMNHEADER | Style, 0, 0, 300, 200, Parent, NULL, NULL, NULL);
    ok(List != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    if (List)
    {
        SendMessageA(List, LVM_SETBKCOLOR, 0, BACKGROUND);
        SendMessageA(List, LVM_SETTEXTBKCOLOR, 0, TextBack);
        Column.cx = 200;
        SendMessageA(List, LVM_INSERTCOLUMNA, 0, (LPARAM)&Column);
        Item.pszText = Text;
        for (i = 0; i < 2; i++)
        {
            Item.iItem = i;
            SendMessageA(List, LVM_INSERTITEMA, 0, (LPARAM)&Item);
        }
        SetFocus(List);
        Item.stateMask = Item.state = LVIS_SELECTED;
        SendMessageA(List, LVM_SETITEMSTATE, 0, (LPARAM)&Item);
        RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);

        Fill = LabelFill(List, 0, Text);
        ok(Fill == 100, "%d%% of the selected label is filled\n", Fill);
        Fill = LabelFill(List, 1, Text);
        ok(Fill < 60, "%d%% of the other label is filled\n", Fill);

        SetFocus(Parent);
        RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        Fill = LabelFill(List, 0, Text);
        if (Style & LVS_SHOWSELALWAYS)
            ok(Fill == 100, "%d%% of the selected label is filled without the focus\n", Fill);
        else
            ok(Fill < 60, "%d%% of the selected label is filled without the focus\n", Fill);
    }
    DestroyWindow(Parent);
    winetest_pop_context();
}

START_TEST(ListViewSelectedFill)
{
    static const DWORD Views[] = { LVS_REPORT, LVS_LIST, LVS_ICON };
    unsigned int i;

    InitCommonControls();
    for (i = 0; i < ARRAYSIZE(Views); i++)
    {
        TestView(Views[i], CLR_NONE);
        TestView(Views[i], BACKGROUND);
        TestView(Views[i] | LVS_SHOWSELALWAYS, CLR_NONE);
    }
}
