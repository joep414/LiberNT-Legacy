/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager lists repaint only the rows and the header whose content changed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "app.h"
#include <apitest.h>
#undef S

#define ROWS 4

struct ListOwner : ITreeListOwner
{
    int Values[ROWS];
    double Heat[ROWS];
    double Total;

    void TLCellText(LPARAM Data, int Column, WCHAR *Buffer, int Count)
    {
        StringCchPrintfW(Buffer, Count, L"%d", Column ? Values[Data] : (int)Data);
    }

    double TLCellHeat(LPARAM Data, int Column)
    {
        return Heat[Data];
    }

    double TLHeaderHeat(int Column)
    {
        return Total;
    }

    void TLHeaderValue(int Column, WCHAR *Buffer, int Count)
    {
        StringCchPrintfW(Buffer, Count, L"%d", (int)(Total * 100));
    }
};

static void
CheckUpdate(HWND List, const RECT *Expected, const char *What)
{
    HRGN Update = CreateRectRgn(0, 0, 0, 0), Wanted = CreateRectRgn(0, 0, 0, 0);
    RECT Box;

    if (Expected)
        SetRectRgn(Wanted, Expected->left, Expected->top, Expected->right, Expected->bottom);
    GetUpdateRgn(List, Update, FALSE);
    GetRgnBox(Update, &Box);
    ok(EqualRgn(Update, Wanted), "%s: the update region is %s\n", What, wine_dbgstr_rect(&Box));
    DeleteObject(Update);
    DeleteObject(Wanted);
    UpdateWindow(List);
}

START_TEST(tree_list)
{
    ListOwner Owner;
    TLColumn Columns[2];
    TLRow Rows[ROWS];
    HWND Parent, List;
    RECT Client, Header, Row;
    int Height;

    g_app.hInst = GetModuleHandleW(NULL);
    g_app.dpi = 96;
    Theme_Apply(FALSE, 96);
    TL_Register();
    ZeroMemory(Columns, sizeof(Columns));
    ZeroMemory(Rows, sizeof(Rows));
    for (int i = 0; i < ROWS; i++)
    {
        Owner.Values[i] = 10 * i;
        Owner.Heat[i] = 0.0;
        Rows[i].key = i + 1;
        Rows[i].data = i;
    }
    Owner.Total = 0.0;
    Columns[0].id = 0;
    Columns[0].width = Columns[0].minWidth = 100;
    Columns[1].id = 1;
    Columns[1].width = Columns[1].minWidth = 100;
    Columns[1].flags = TLC_HEAT;

    Parent = CreateWindowExW(WS_EX_TOPMOST, L"Static", L"", WS_POPUP | WS_VISIBLE, 0, 0, 400, 300, NULL, NULL,
                             g_app.hInst, NULL);
    List = TL_Create(Parent, &Owner, TRUE);
    ok(List != NULL, "no list, error %lu\n", GetLastError());
    if (!List)
        return;
    MoveWindow(List, 0, 0, 400, 300, FALSE);
    TL_SetColumns(List, Columns, 2);
    TL_SetRows(List, Rows, ROWS);
    UpdateWindow(List);

    Height = MulDiv(35, 96, 96);
    GetClientRect(List, &Client);
    SetRect(&Header, 0, 0, Client.right, MulDiv(48, 96, 96));
    SetRect(&Row, 0, Header.bottom + 2 * Height, Client.right, Header.bottom + 3 * Height);

    TL_SetRows(List, Rows, ROWS);
    CheckUpdate(List, NULL, "same content");

    Owner.Values[2]++;
    TL_SetRows(List, Rows, ROWS);
    CheckUpdate(List, &Row, "changed text");
    TL_SetRows(List, Rows, ROWS);
    CheckUpdate(List, NULL, "after the changed text");

    Owner.Heat[2] = 1.0;
    TL_SetRows(List, Rows, ROWS);
    CheckUpdate(List, &Row, "changed heat");

    Owner.Total = 0.5;
    TL_SetRows(List, Rows, ROWS);
    CheckUpdate(List, &Header, "changed header");

    /* Only half of the row is painted with its new content, so the row is still out of date */
    Owner.Values[2]++;
    Row.right /= 2;
    InvalidateRect(List, &Row, FALSE);
    UpdateWindow(List);
    Row.right = Client.right;
    TL_SetRows(List, Rows, ROWS);
    CheckUpdate(List, &Row, "row painted in part");

    TL_SetRows(List, Rows, ROWS - 1);
    CheckUpdate(List, &Client, "a row less");
    DestroyWindow(Parent);
}
