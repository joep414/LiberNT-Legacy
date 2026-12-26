/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that the hex editor repaints only the lines whose selection changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>
#define __WINE_DEBUG_H
#undef ARRAY_SIZE
#undef rct2
#include <hexedit.c>

HMENU hPopupMenus = NULL;

#define LINES 12

static HWND g_Edit;
static PHEXEDIT_DATA g_Data;

static INT
DirtyLines(DWORD *Mask)
{
    HRGN Region = CreateRectRgn(0, 0, 0, 0);
    INT Line, Count = 0;

    *Mask = 0;
    if (GetUpdateRgn(g_Edit, Region, FALSE) > NULLREGION)
    {
        for (Line = 0; Line < LINES; Line++)
        {
            RECT rc = { 0, Line * g_Data->LineHeight, 10000, (Line + 1) * g_Data->LineHeight };

            if (RectInRegion(Region, &rc))
            {
                *Mask |= 1 << Line;
                Count++;
            }
        }
    }
    DeleteObject(Region);
    return Count;
}

static VOID
Capture(DWORD *Pixels, INT cx, INT cy)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), cx, -cy, 1, 32, BI_RGB } };
    PVOID Bits = NULL;
    HDC hdc = GetDC(g_Edit), hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ hOld = SelectObject(hdcMem, hbm);

    BitBlt(hdcMem, 0, 0, cx, cy, hdc, 0, 0, SRCCOPY);
    GdiFlush();
    CopyMemory(Pixels, Bits, cx * cy * sizeof(DWORD));
    SelectObject(hdcMem, hOld);
    DeleteObject(hbm);
    DeleteDC(hdcMem);
    ReleaseDC(g_Edit, hdc);
}

static VOID
CheckPicture(const char *Step)
{
    RECT rc;
    DWORD *Partial, *Whole;
    INT i, Different = 0;

    GetClientRect(g_Edit, &rc);
    Partial = HeapAlloc(GetProcessHeap(), 0, rc.right * rc.bottom * sizeof(DWORD));
    Whole = HeapAlloc(GetProcessHeap(), 0, rc.right * rc.bottom * sizeof(DWORD));
    HideCaret(g_Edit);
    UpdateWindow(g_Edit);
    Capture(Partial, rc.right, rc.bottom);
    InvalidateRect(g_Edit, NULL, FALSE);
    UpdateWindow(g_Edit);
    Capture(Whole, rc.right, rc.bottom);
    ShowCaret(g_Edit);
    for (i = 0; i < rc.right * rc.bottom; i++)
        Different += ((Partial[i] ^ Whole[i]) & 0xFFFFFF) != 0;
    ok(Different == 0, "%s: %d pixels differ from a whole repaint\n", Step, Different);
    HeapFree(GetProcessHeap(), 0, Partial);
    HeapFree(GetProcessHeap(), 0, Whole);
}

static VOID
Select(INT Start, INT End)
{
    g_Data->SelStart = Start;
    g_Data->SelEnd = g_Data->Index = End;
    g_Data->CaretCol = End % g_Data->ColumnsPerLine;
    g_Data->CaretLine = End / g_Data->ColumnsPerLine;
    InvalidateRect(g_Edit, NULL, FALSE);
    UpdateWindow(g_Edit);
}

START_TEST(HexEditRepaint)
{
    BYTE Buffer[8 * LINES];
    INT i, Columns, Count;
    DWORD Mask;
    POINTS Pt;

    for (i = 0; i < _countof(Buffer); i++)
        Buffer[i] = (BYTE)(i * 7);
    ok(RegisterHexEditorClass(GetModuleHandleW(NULL)) != 0, "no window class\n");
    g_Edit = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, HEX_EDIT_CLASS_NAME, NULL, WS_POPUP, 0, 0, 500, 400,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!g_Edit)
    {
        skip("no window\n");
        return;
    }
    g_Data = (PHEXEDIT_DATA)GetWindowLongPtrW(g_Edit, 0);
    SendMessageW(g_Edit, WM_SETFONT, 0, FALSE);
    ShowWindow(g_Edit, SW_SHOWNOACTIVATE);
    ok(g_Data->LineHeight > 0, "no line height\n");
    HexEdit_LoadBuffer(g_Edit, Buffer, sizeof(Buffer));
    Columns = g_Data->ColumnsPerLine;
    ok(Columns == 8, "%d columns\n", Columns);

    Select(0, 0);
    ok(DirtyLines(&Mask) == 0, "dirty after a repaint\n");
    HEXEDIT_WM_KEYDOWN(g_Data, VK_RIGHT);
    Count = DirtyLines(&Mask);
    ok(Count == 0, "moving the caret repainted %d lines\n", Count);
    CheckPicture("right");

    Select(3 * Columns + 2, 5 * Columns + 1);
    HEXEDIT_WM_KEYDOWN(g_Data, VK_DOWN);
    Count = DirtyLines(&Mask);
    ok(Mask == 0x38, "dropping a selection repainted lines %lx\n", Mask);
    CheckPicture("drop");

    Select(Columns, 3 * Columns);
    HEXEDIT_WM_KEYDOWN(g_Data, VK_LEFT);
    DirtyLines(&Mask);
    ok(Mask == 0x6, "dropping whole lines repainted lines %lx\n", Mask);
    CheckPicture("drop lines");

    Select(Columns, Columns + 3);
    SetCapture(g_Edit);
    g_Data->EditingField = TRUE;
    Pt.x = g_Data->LeftMargin + (4 + g_Data->AddressSpacing + 3 * 5) * g_Data->CharWidth;
    Pt.y = 3 * g_Data->LineHeight + 1;
    HEXEDIT_WM_MOUSEMOVE(g_Data, MK_LBUTTON, Pt);
    ok(g_Data->SelStart == Columns && g_Data->SelEnd / Columns == 3, "selected %d to %d\n", g_Data->SelStart,
       g_Data->SelEnd);
    DirtyLines(&Mask);
    ok(Mask == 0xE, "growing a selection repainted lines %lx\n", Mask);
    CheckPicture("grow");
    HEXEDIT_WM_MOUSEMOVE(g_Data, MK_LBUTTON, Pt);
    Count = DirtyLines(&Mask);
    ok(Count == 0, "a move inside a byte repainted %d lines\n", Count);
    Pt.y = 2 * g_Data->LineHeight + 1;
    HEXEDIT_WM_MOUSEMOVE(g_Data, MK_LBUTTON, Pt);
    DirtyLines(&Mask);
    ok(Mask == 0xC, "shrinking a selection repainted lines %lx\n", Mask);
    CheckPicture("shrink");
    ReleaseCapture();
    DestroyWindow(g_Edit);
}

const struct test winetest_testlist[] =
{
    { "HexEditRepaint", func_HexEditRepaint },
    { 0, 0 }
};
