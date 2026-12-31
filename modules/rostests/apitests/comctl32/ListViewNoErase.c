/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a list view leaves on the screen when it is invalidated without erasing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

#define BACK RGB(10, 200, 30)
#define OLD RGB(250, 0, 250)

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static void TestList(DWORD ExStyle, DWORD View, UINT Items, BOOL Part)
{
    LVITEMW Item = { LVIF_TEXT };
    RECT Rect = { 100, 100, 160, 160 };
    COLORREF Expected = (ExStyle & LVS_EX_DOUBLEBUFFER) ? BACK : OLD;
    HWND List;
    HBRUSH Brush = CreateSolidBrush(OLD);
    WCHAR Text[] = L"a";
    HDC Dc;
    UINT i;

    winetest_push_context("ex %lx view %lx items %u part %d", ExStyle, View, Items, Part);
    List = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, WC_LISTVIEWW, NULL,
                           WS_POPUP | WS_VISIBLE | LVS_SHAREIMAGELISTS | View, 50, 50, 300, 300, NULL, NULL, NULL, NULL);
    ok(List != NULL, "error %lu\n", GetLastError());
    SendMessageW(List, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, ExStyle);
    SendMessageW(List, LVM_SETBKCOLOR, 0, BACK);
    Item.pszText = Text;
    for (i = 0; i < Items; i++)
        SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
    InvalidateRect(List, NULL, TRUE);
    UpdateWindow(List);
    Pump();

    Dc = GetDC(List);
    ok_int(GetPixel(Dc, 130, 130), BACK);
    FillRect(Dc, &Rect, Brush);
    ok_int(GetPixel(Dc, 130, 130), OLD);
    if (Part)
    {
        Rect.right = 140;
        InvalidateRect(List, &Rect, FALSE);
    }
    else
    {
        InvalidateRect(List, NULL, FALSE);
    }
    UpdateWindow(List);
    ok_int(GetPixel(Dc, 130, 130), Expected);
    if (Part)
        ok_int(GetPixel(Dc, 150, 130), OLD);
    ReleaseDC(List, Dc);
    DestroyWindow(List);
    DeleteObject(Brush);
    winetest_pop_context();
}

START_TEST(ListViewNoErase)
{
    INITCOMMONCONTROLSEX Classes = { sizeof(Classes), ICC_LISTVIEW_CLASSES };
    static const DWORD Views[] = { LVS_REPORT, LVS_REPORT | LVS_OWNERDATA, LVS_ICON, LVS_LIST };
    UINT View, Items;

    InitCommonControlsEx(&Classes);
    for (View = 0; View < ARRAYSIZE(Views); View++)
    {
        for (Items = 0; Items < ((Views[View] & LVS_OWNERDATA) ? 1 : 2); Items++)
        {
            TestList(0, Views[View], Items, FALSE);
            TestList(LVS_EX_DOUBLEBUFFER, Views[View], Items, FALSE);
            TestList(LVS_EX_DOUBLEBUFFER, Views[View], Items, TRUE);
        }
    }
}
