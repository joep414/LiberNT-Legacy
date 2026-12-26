/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that Calculator repaints only what a key press or a hover changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <shellframe.h>
#define STANDALONE
#include <apitest.h>
#undef S
#include "skipcontrast.h"

#define wWinMain CalcMain
#define private public
#define protected public
#include <main.cpp>
#undef protected
#undef private
#undef wWinMain

static CalculatorWindow Calc;

static BOOL
Dirty(const RECT &Rect)
{
    HRGN Region = CreateRectRgn(0, 0, 0, 0);
    BOOL Result = GetUpdateRgn(Calc.Window(), Region, FALSE) > NULLREGION && RectInRegion(Region, &Rect);

    DeleteObject(Region);
    return Result;
}

static int
FindKey(CALC_KEY Key)
{
    for (int Index = 0; Index < Calc.m_ControlCount; Index++)
    {
        if (Calc.m_Controls[Index].Kind != KindNavigation && Calc.m_Controls[Index].Kind != KindHistory &&
            Calc.m_Controls[Index].Kind != KindBase && Calc.m_Controls[Index].Value == Key)
            return Index;
    }
    return -1;
}

static int
DirtyControls(void)
{
    int Count = 0;

    for (int Index = 0; Index < Calc.m_ControlCount; Index++)
        Count += Dirty(Calc.m_Controls[Index].Rect);
    return Count;
}

static ULONG *
Capture(SIZE *Size)
{
    RECT Client;
    HDC Dc = GetDC(Calc.Window()), Memory = CreateCompatibleDC(Dc);
    BITMAPINFO Info = {};
    PVOID Bits = NULL;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    ULONG *Pixels;

    GetClientRect(Calc.Window(), &Client);
    Size->cx = Client.right;
    Size->cy = Client.bottom;
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = Client.right;
    Info.bmiHeader.biHeight = -Client.bottom;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    Old = SelectObject(Memory, Bitmap);
    ok(BitBlt(Memory, 0, 0, Client.right, Client.bottom, Dc, 0, 0, SRCCOPY), "BitBlt failed\n");
    GdiFlush();
    Pixels = (ULONG *)HeapAlloc(GetProcessHeap(), 0, Client.right * Client.bottom * sizeof(ULONG));
    CopyMemory(Pixels, Bits, Client.right * Client.bottom * sizeof(ULONG));
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(Calc.Window(), Dc);
    return Pixels;
}

static void
CheckPicture(const char *Step)
{
    SIZE Size;
    ULONG *Partial, *Whole;
    int Different = 0, First = 0;

    UpdateWindow(Calc.Window());
    Partial = Capture(&Size);
    InvalidateRect(Calc.Window(), NULL, FALSE);
    UpdateWindow(Calc.Window());
    Whole = Capture(&Size);
    for (int Index = 0; Index < Size.cx * Size.cy; Index++)
    {
        if (((Partial[Index] ^ Whole[Index]) & 0xFFFFFF) && !Different++)
            First = Index;
    }
    ok(Different == 0, "%s: %d pixels differ from a whole repaint, first at %d,%d\n", Step, Different,
       (int)(First % Size.cx), (int)(First / Size.cx));
    HeapFree(GetProcessHeap(), 0, Partial);
    HeapFree(GetProcessHeap(), 0, Whole);
}

static void
Settle(void)
{
    SendMessageW(Calc.Window(), WM_TIMER, FLASH_TIMER, 0);
    UpdateWindow(Calc.Window());
}

static void
TestKeyboard(void)
{
    int One, Two, Seven;

    Settle();
    One = FindKey(CALC_KEY_1);
    Two = FindKey(CALC_KEY_2);
    Seven = FindKey(CALC_KEY_7);
    SendMessageW(Calc.Window(), WM_CHAR, '1', 0);
    ok(Dirty(Calc.m_Display), "a digit did not repaint the display\n");
    ok(Dirty(Calc.m_Controls[One].Rect), "a digit did not flash its key\n");
    ok(!Dirty(Calc.m_Controls[Seven].Rect), "a digit repainted another key\n");
    ok(!Dirty(Calc.m_Header), "a digit repainted the header\n");
    ok(DirtyControls() == 1, "a digit repainted %d controls\n", DirtyControls());
    CheckPicture("first digit");

    SendMessageW(Calc.Window(), WM_CHAR, '2', 0);
    ok(Dirty(Calc.m_Controls[One].Rect), "the key of the digit before was left lit\n");
    ok(Dirty(Calc.m_Controls[Two].Rect), "the second digit did not flash its key\n");
    ok(DirtyControls() == 2, "the second digit repainted %d controls\n", DirtyControls());
    CheckPicture("second digit");

    SendMessageW(Calc.Window(), WM_TIMER, FLASH_TIMER, 0);
    ok(DirtyControls() == 1, "the end of a flash repainted %d controls\n", DirtyControls());
    ok(!Dirty(Calc.m_Display), "the end of a flash repainted the display\n");
    CheckPicture("end of flash");
}

static LPARAM
Center(int Index)
{
    const RECT &Rect = Calc.m_Controls[Index].Rect;

    return MAKELPARAM((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2);
}

static void
TestMouse(void)
{
    int Five = FindKey(CALC_KEY_5), Six = FindKey(CALC_KEY_6);

    Settle();
    SendMessageW(Calc.Window(), WM_MOUSEMOVE, 0, Center(Five));
    ok(DirtyControls() == 1, "a hover repainted %d controls\n", DirtyControls());
    ok(!Dirty(Calc.m_Display), "a hover repainted the display\n");
    CheckPicture("hover");
    SendMessageW(Calc.Window(), WM_MOUSEMOVE, 0, Center(Six));
    ok(DirtyControls() == 2, "a move to the next key repainted %d controls\n", DirtyControls());
    CheckPicture("next hover");
    SendMessageW(Calc.Window(), WM_LBUTTONDOWN, MK_LBUTTON, Center(Six));
    CheckPicture("press");
    SendMessageW(Calc.Window(), WM_LBUTTONUP, 0, Center(Six));
    ok(Dirty(Calc.m_Display), "a click did not repaint the display\n");
    ok(DirtyControls() == 1, "a click repainted %d controls\n", DirtyControls());
    CheckPicture("click");
    SendMessageW(Calc.Window(), WM_MOUSELEAVE, 0, 0);
    ok(DirtyControls() == 1, "a leave repainted %d controls\n", DirtyControls());
    CheckPicture("leave");
}

static void
TestEveryKey(CALC_MODE Mode)
{
    static const CALC_KEY Keys[] =
    {
        CALC_KEY_1, CALC_KEY_POINT, CALC_KEY_5, CALC_KEY_MEMORY_STORE, CALC_KEY_ADD, CALC_KEY_2, CALC_KEY_EQUALS,
        CALC_KEY_INVERSE, CALC_KEY_HYPERBOLIC, CALC_KEY_ANGLE, CALC_KEY_FORMAT, CALC_KEY_SIN, CALC_KEY_INVERSE,
        CALC_KEY_HEX, CALC_KEY_A, CALC_KEY_WORD, CALC_KEY_BIN, CALC_KEY_1, CALC_KEY_NOT, CALC_KEY_DEC,
        CALC_KEY_MEMORY_RECALL, CALC_KEY_DIVIDE, CALC_KEY_0, CALC_KEY_EQUALS, CALC_KEY_CLEAR, CALC_KEY_MEMORY_CLEAR,
        CALC_KEY_7, CALC_KEY_BACK
    };
    char Step[64];

    Calc.SetMode(Mode);
    CheckPicture("mode");
    for (UINT Index = 0; Index < ARRAYSIZE(Keys); Index++)
    {
        if (FindKey(Keys[Index]) < 0 && !(Mode == CALC_MODE_PROGRAMMER && Keys[Index] >= CALC_KEY_HEX))
            continue;
        Calc.PressFromKeyboard(Keys[Index]);
        ok(!Dirty(Calc.m_Header), "mode %d, step %u repainted the header\n", Mode, Index);
        StringCchPrintfA(Step, ARRAYSIZE(Step), "mode %d, step %u", Mode, Index);
        CheckPicture(Step);
    }
    if (Mode != CALC_MODE_PROGRAMMER)
    {
        int Item;

        Calc.ShowHistory(TRUE);
        CheckPicture("history");
        Item = Calc.m_ControlCount - 1;
        SendMessageW(Calc.Window(), WM_MOUSEMOVE, 0, Center(Item));
        CheckPicture("history hover");
        Calc.ShowHistory(FALSE);
        CheckPicture("history closed");
    }
}

START_TEST(CalcRepaint)
{
    Instance = GetModuleHandleW(NULL);
    SkipContrast();
    ok(Startup(), "Startup failed\n");
    if (!Calc.Create(CALC_CLASS, L"", NULL, ViewSize.cx, ViewSize.cy, SW_HIDE))
    {
        skip("no window\n");
        return;
    }
    Calc.FitView();
    SetWindowPos(Calc.Window(), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    TestKeyboard();
    TestMouse();
    TestEveryKey(CALC_MODE_SCIENTIFIC);
    TestEveryKey(CALC_MODE_PROGRAMMER);
    TestEveryKey(CALC_MODE_STANDARD);
}

extern "C" const struct test winetest_testlist[] =
{
    { "CalcRepaint", func_CalcRepaint },
    { 0, 0 }
};
