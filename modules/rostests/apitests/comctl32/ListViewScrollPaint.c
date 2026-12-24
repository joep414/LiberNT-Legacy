/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that waiting wheel notches scroll a list view once and that a scroll shows the moved and the new rows together
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

#define LIST_WIDTH  300
#define LIST_HEIGHT 201
#define ITEM_COUNT  200
#define WM_PROBE    (WM_APP + 1)

typedef enum _SUBCLASS_MODE
{
    SubclassNone,
    SubclassDestroy,
    SubclassSwallowPaint,
    SubclassPrintPaint
} SUBCLASS_MODE;

static HWND Parent, List;
static WNDPROC OldProc;
static SUBCLASS_MODE Mode;
static UINT Paints, WheelsSeen, WheelsToParent, ScrollsBegun, ScrollsEnded, Shown;
static INT ProbedTop;
static BOOL Watch;
static DWORD Before[LIST_WIDTH * LIST_HEIGHT], Now[LIST_WIDTH * LIST_HEIGHT], Fresh[LIST_WIDTH * LIST_HEIGHT];

static
VOID
Capture(
    _Out_writes_(LIST_WIDTH * LIST_HEIGHT) DWORD *Bits)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), LIST_WIDTH, -LIST_HEIGHT, 1, 32, BI_RGB } };
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, LIST_WIDTH, LIST_HEIGHT);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    RECT Rect;

    GetWindowRect(List, &Rect);
    BitBlt(Memory, 0, 0, LIST_WIDTH, LIST_HEIGHT, Screen, Rect.left, Rect.top, SRCCOPY);
    SelectObject(Memory, Old);
    GetDIBits(Memory, Bitmap, 0, LIST_HEIGHT, Bits, &Info, DIB_RGB_COLORS);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static
LONG
Different(
    _In_reads_(LIST_WIDTH * LIST_HEIGHT) const DWORD *Left,
    _In_reads_(LIST_WIDTH * LIST_HEIGHT) const DWORD *Right)
{
    LONG Count = 0;

    for (LONG i = 0; i < LIST_WIDTH * LIST_HEIGHT; i++)
        Count += ((Left[i] ^ Right[i]) & 0xFFFFFF) != 0;
    return Count;
}

static
VOID
CheckCurrent_(
    _In_ int Line,
    _In_z_ const char *Step)
{
    LONG First = 0;

    Capture(Now);
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    Capture(Fresh);
    while (First < LIST_WIDTH * LIST_HEIGHT - 1 && !((Now[First] ^ Fresh[First]) & 0xFFFFFF))
        First++;
    ok_(__FILE__, Line)(Different(Now, Fresh) == 0, "%s: %ld pixels are out of date, the first at %ld,%ld: %06lx, not %06lx\n",
                        Step, Different(Now, Fresh), First % LIST_WIDTH, First / LIST_WIDTH, Now[First] & 0xFFFFFF,
                        Fresh[First] & 0xFFFFFF);
}

static
LRESULT
CALLBACK
ParentProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (Message == WM_NOTIFY && ((NMHDR *)lParam)->hwndFrom == List)
    {
        switch (((NMHDR *)lParam)->code)
        {
            case LVN_BEGINSCROLL:
                ScrollsBegun++;
                break;
            case LVN_ENDSCROLL:
                ScrollsEnded++;
                break;
            case NM_CUSTOMDRAW:
                if (((NMCUSTOMDRAW *)lParam)->dwDrawStage == CDDS_PREPAINT)
                {
                    Paints++;
                    return CDRF_NOTIFYITEMDRAW;
                }
                if (Watch && ((NMCUSTOMDRAW *)lParam)->dwDrawStage == CDDS_ITEMPREPAINT)
                {
                    Capture(Now);
                    Shown = max(Shown, (UINT)Different(Before, Now));
                }
                return CDRF_DODEFAULT;
        }
    }
    if (Message == WM_MOUSEWHEEL)
    {
        WheelsToParent++;
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static
LRESULT
CALLBACK
ListProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (Message == WM_PROBE)
    {
        ProbedTop = (INT)SendMessageW(Window, LVM_GETTOPINDEX, 0, 0);
        return 0;
    }
    if (Message == WM_MOUSEWHEEL)
    {
        WheelsSeen++;
        if (Mode == SubclassDestroy && WheelsSeen == 2)
        {
            DestroyWindow(Window);
            return 0;
        }
    }
    if (Message == WM_PAINT && Mode == SubclassSwallowPaint)
    {
        Paints++;
        ValidateRect(Window, NULL);
        return 0;
    }
    if (Message == WM_PAINT && Mode == SubclassPrintPaint)
    {
        PAINTSTRUCT Paint;
        HDC Client = BeginPaint(Window, &Paint), Memory = CreateCompatibleDC(Client);
        HBITMAP Bitmap = CreateCompatibleBitmap(Client, LIST_WIDTH, LIST_HEIGHT);
        HGDIOBJ Old = SelectObject(Memory, Bitmap);
        RECT Rect = { 0, 0, LIST_WIDTH, LIST_HEIGHT };

        FillRect(Memory, &Rect, GetSysColorBrush(COLOR_WINDOW));
        CallWindowProcW(OldProc, Window, WM_PRINTCLIENT, (WPARAM)Memory, PRF_CLIENT);
        BitBlt(Client, 0, 0, LIST_WIDTH, LIST_HEIGHT, Memory, 0, 0, SRCCOPY);
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
        DeleteDC(Memory);
        EndPaint(Window, &Paint);
        return 0;
    }
    return CallWindowProcW(OldProc, Window, Message, wParam, lParam);
}

static
VOID
Drain(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static
VOID
Reset(VOID)
{
    Paints = WheelsSeen = WheelsToParent = ScrollsBegun = ScrollsEnded = Shown = 0;
    ProbedTop = -1;
}

static
VOID
CreateList(
    _In_ DWORD View,
    _In_ DWORD Extended,
    _In_ SUBCLASS_MODE Subclass)
{
    LVCOLUMNW Column = { LVCF_TEXT | LVCF_WIDTH };
    LVITEMW Item = { LVIF_TEXT };
    WCHAR Text[32];

    Mode = SubclassNone;
    List = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | View, 0, 0, LIST_WIDTH, LIST_HEIGHT,
                           Parent, NULL, NULL, NULL);
    ok(List != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    OldProc = (WNDPROC)SetWindowLongPtrW(List, GWLP_WNDPROC, (LONG_PTR)ListProc);
    SendMessageW(List, LVM_SETEXTENDEDLISTVIEWSTYLE, Extended, Extended);
    for (INT i = 0; i < 3; i++)
    {
        Column.pszText = Text;
        Column.cx = 150;
        wsprintfW(Text, L"Column %d", i);
        SendMessageW(List, LVM_INSERTCOLUMNW, i, (LPARAM)&Column);
    }
    for (INT i = 0; i < ITEM_COUNT; i++)
    {
        Item.iItem = i;
        Item.iSubItem = 0;
        Item.pszText = Text;
        wsprintfW(Text, L"%c%d", L'A' + i % 26, i);
        SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
        Item.iSubItem = 1;
        wsprintfW(Text, L"%d", i * 7919);
        SendMessageW(List, LVM_SETITEMTEXTW, i, (LPARAM)&Item);
    }
    UpdateWindow(List);
    Drain();
    Mode = Subclass;
    Reset();
}

static
INT
Position(
    _In_ INT Bar)
{
    return GetScrollPos(List, Bar);
}

static
VOID
PostWheel(
    _In_ SHORT Delta,
    _In_ WORD Keys)
{
    POINT Point = { 40, 100 };

    ClientToScreen(List, &Point);
    ok(PostMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(Keys, Delta), MAKELPARAM(Point.x, Point.y)), "PostMessageW failed\n");
}

static
VOID
DispatchOne(VOID)
{
    MSG Message;

    ok(PeekMessageW(&Message, List, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_REMOVE), "No wheel message is waiting\n");
    DispatchMessageW(&Message);
}

static
BOOL
WheelWaits(VOID)
{
    MSG Message;

    return PeekMessageW(&Message, NULL, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_NOREMOVE);
}

/* Waiting notches end where the same notches end one at a time */
static
VOID
TestTotals(VOID)
{
    static const struct
    {
        const char *Name;
        DWORD View;
        INT Bar;
    } Views[] =
    {
        { "details", LVS_REPORT, SB_VERT },
        { "icons", LVS_ICON | LVS_AUTOARRANGE, SB_VERT },
        { "list", LVS_LIST, SB_HORZ },
    };
    static const struct
    {
        const char *Name;
        SHORT Deltas[7];
    } Rolls[] =
    {
        { "five notches", { -120, -120, -120, -120, -120 } },
        { "small steps", { -40, -50, -40, -70, -30, -200 } },
        { "up at the top, then down", { 120, 120, -120, -120 } },
        { "down and up", { -120, -120, 120, -120, 120, 120, 120 } },
    };

    for (UINT i = 0; i < ARRAYSIZE(Views); i++)
    {
        for (UINT j = 0; j < ARRAYSIZE(Rolls); j++)
        {
            INT OneByOne, Waiting;
            UINT Count = 0;

            winetest_push_context("%s, %s", Views[i].Name, Rolls[j].Name);
            CreateList(Views[i].View, LVS_EX_DOUBLEBUFFER, SubclassNone);
            for (UINT k = 0; k < ARRAYSIZE(Rolls[j].Deltas) && Rolls[j].Deltas[k]; k++)
                SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, Rolls[j].Deltas[k]), 0);
            OneByOne = Position(Views[i].Bar);
            DestroyWindow(List);

            CreateList(Views[i].View, LVS_EX_DOUBLEBUFFER, SubclassNone);
            for (; Count < ARRAYSIZE(Rolls[j].Deltas) && Rolls[j].Deltas[Count]; Count++)
                PostWheel(Rolls[j].Deltas[Count], 0);
            Drain();
            Waiting = Position(Views[i].Bar);
            ok(Waiting == OneByOne, "Waiting notches scrolled to %d, one at a time to %d\n", Waiting, OneByOne);
            ok(WheelsSeen == Count, "The window saw %u of %u notches\n", WheelsSeen, Count);
            Capture(Now);
            InvalidateRect(List, NULL, TRUE);
            UpdateWindow(List);
            Capture(Fresh);
            ok(Different(Now, Fresh) == 0, "%ld pixels are out of date\n", Different(Now, Fresh));
            DestroyWindow(List);
            winetest_pop_context();
        }
    }
}

static
VOID
TestMerge(VOID)
{
    INT One;

    CreateList(LVS_REPORT, LVS_EX_DOUBLEBUFFER, SubclassNone);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    One = Position(SB_VERT);
    ok(One > 0, "One notch scrolled to %d\n", One);
    ok(Paints == 1, "One notch painted %u times\n", Paints);

    Reset();
    for (UINT i = 0; i < 5; i++)
        PostWheel(-120, 0);
    DispatchOne();
    ok(!WheelWaits(), "Notches still wait\n");
    ok(Position(SB_VERT) == 6 * One, "Five waiting notches scrolled to %d, one to %d\n", Position(SB_VERT), One);
    ok(Paints == 1, "Five waiting notches painted %u times\n", Paints);
    ok(WheelsSeen == 5, "The window saw %u of 5 notches\n", WheelsSeen);
    ok(ScrollsBegun == 1 && ScrollsEnded == 1, "%u scrolls began and %u ended\n", ScrollsBegun, ScrollsEnded);
    Drain();
    ok(Position(SB_VERT) == 6 * One && Paints == 1, "The scroll went on to %d with %u paints\n", Position(SB_VERT), Paints);

    /* The other direction, another message and another key state each end the run */
    Reset();
    PostWheel(-120, 0);
    PostWheel(120, 0);
    DispatchOne();
    ok(WheelWaits() && Position(SB_VERT) == 7 * One, "A notch back was taken with a notch on: at %d\n", Position(SB_VERT));
    Drain();
    ok(Position(SB_VERT) == 6 * One, "A notch back went to %d\n", Position(SB_VERT));

    Reset();
    PostWheel(-120, 0);
    PostMessageW(List, WM_PROBE, 0, 0);
    PostWheel(-120, 0);
    Drain();
    ok(ProbedTop == 7 * One, "A message between two notches saw the list at %d, not at %d\n", ProbedTop, 7 * One);
    ok(Position(SB_VERT) == 8 * One, "Notches around a message went to %d\n", Position(SB_VERT));

    Reset();
    PostWheel(-120, 0);
    PostWheel(-120, MK_CONTROL);
    DispatchOne();
    ok(WheelWaits() && WheelsToParent == 0, "A notch with Ctrl was taken with one without\n");
    Drain();
    ok(WheelsToParent == 1, "The parent got %u notches with Ctrl\n", WheelsToParent);
    ok(Position(SB_VERT) == 9 * One, "A notch with Ctrl went to %d\n", Position(SB_VERT));
    DestroyWindow(List);

    CreateList(LVS_REPORT, LVS_EX_DOUBLEBUFFER, SubclassDestroy);
    for (UINT i = 0; i < 4; i++)
        PostWheel(-120, 0);
    Drain();
    ok(!IsWindow(List), "The list was not destroyed\n");
    ok(WheelsSeen == 2, "The window saw %u notches\n", WheelsSeen);
}

static
VOID
CheckTogether_(
    _In_ int Line,
    _In_z_ const char *Step,
    _In_ UINT Message,
    _In_ WPARAM wParam)
{
    MSG Peek;

    while (PeekMessageW(&Peek, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Peek);
    Reset();
    Capture(Before);
    Watch = TRUE;
    SendMessageW(List, Message, wParam, 0);
    Watch = FALSE;
    ok_(__FILE__, Line)(Paints != 0, "%s: nothing was painted\n", Step);
    ok_(__FILE__, Line)(Shown == 0, "%s: %u pixels changed before the new rows were ready\n", Step, Shown);
    Capture(Now);
    ok_(__FILE__, Line)(Different(Before, Now) != 0, "%s: nothing was scrolled\n", Step);
    ok_(__FILE__, Line)(!GetUpdateRect(List, NULL, FALSE), "%s: a part still waits for paint\n", Step);
    CheckCurrent_(Line, Step);
}
#define CheckTogether(Step, Message, wParam) CheckTogether_(__LINE__, Step, Message, wParam)

/* The screen keeps the old picture until the new rows are drawn: no frame shows moved rows beside a gap */
static
VOID
TestTogether(VOID)
{
    static const struct
    {
        const char *Name;
        DWORD View;
        BOOL Vertical;
    } Views[] =
    {
        { "details", LVS_REPORT, TRUE },
        { "details without a header", LVS_REPORT | LVS_NOCOLUMNHEADER, TRUE },
        { "icons", LVS_ICON | LVS_AUTOARRANGE, TRUE },
        { "list", LVS_LIST, FALSE },
    };

    for (UINT i = 0; i < ARRAYSIZE(Views); i++)
    {
        UINT Scroll = Views[i].Vertical ? WM_VSCROLL : WM_HSCROLL;

        winetest_push_context("%s", Views[i].Name);
        CreateList(Views[i].View, LVS_EX_DOUBLEBUFFER, SubclassNone);
        CheckTogether("notch on", WM_MOUSEWHEEL, MAKEWPARAM(0, -120));
        CheckTogether("notch on again", WM_MOUSEWHEEL, MAKEWPARAM(0, -120));
        CheckTogether("notch back", WM_MOUSEWHEEL, MAKEWPARAM(0, 120));
        CheckTogether("line", Scroll, SB_LINEDOWN);
        CheckTogether("page", Scroll, SB_PAGEDOWN);
        CheckTogether("page back", Scroll, SB_PAGEUP);
        DestroyWindow(List);
        winetest_pop_context();
    }

    CreateList(LVS_REPORT, LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES, SubclassNone);
    CheckTogether("grid lines", WM_MOUSEWHEEL, MAKEWPARAM(0, -120));
    SendMessageW(List, LVM_SETBKCOLOR, 0, CLR_NONE);
    SendMessageW(List, LVM_SETTEXTBKCOLOR, 0, CLR_NONE);
    SendMessageW(List, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_TRANSPARENTBKGND, LVS_EX_TRANSPARENTBKGND);
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    CheckTogether("no background colour", WM_MOUSEWHEEL, MAKEWPARAM(0, -120));
    DestroyWindow(List);
}

static
VOID
CheckContents_(
    _In_ int Line,
    _In_z_ const char *Step,
    _In_ INT Expected)
{
    UpdateWindow(List);
    CheckCurrent_(Line, Step);
    ok_(__FILE__, Line)(Position(SB_VERT) == Expected, "%s: scrolled to %d, not to %d\n", Step, Position(SB_VERT), Expected);
}
#define CheckContents(Step, Expected) CheckContents_(__LINE__, Step, Expected)

/* A list that cannot wait for its new rows still ends with the right contents */
static
VOID
TestOtherPaints(VOID)
{
    RECT Rect = { 20, 60, 200, 90 };
    HWND Cover;
    INT One;

    CreateList(LVS_REPORT, LVS_EX_DOUBLEBUFFER, SubclassNone);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    One = Position(SB_VERT);

    InvalidateRect(List, &Rect, TRUE);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    CheckContents("part of the list waits for paint", 2 * One);

    Cover = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"Static", L"", WS_POPUP | WS_VISIBLE, 60, 80, 90,
                            LIST_HEIGHT, NULL, NULL, NULL, NULL);
    UpdateWindow(Cover);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    CheckContents("partly covered", 4 * One);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, 120), 0);
    CheckContents("partly covered, back", 3 * One);
    DestroyWindow(Cover);
    Cover = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"Static", L"", WS_POPUP | WS_VISIBLE, 0, 100, LIST_WIDTH,
                            LIST_HEIGHT, NULL, NULL, NULL, NULL);
    UpdateWindow(Cover);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    CheckContents("new rows covered", 4 * One);
    DestroyWindow(Cover);
    CheckContents("uncovered", 4 * One);

    SendMessageW(List, WM_SETREDRAW, FALSE, 0);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    SendMessageW(List, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(List, NULL, TRUE);
    CheckContents("redraw off", 5 * One);

    ShowWindow(List, SW_HIDE);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    ShowWindow(List, SW_SHOWNA);
    CheckContents("hidden", 6 * One);

    SendMessageW(List, LVM_SETBKCOLOR, 0, CLR_NONE);
    InvalidateRect(List, NULL, TRUE);
    UpdateWindow(List);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    CheckContents("no background", 7 * One);
    DestroyWindow(List);

    CreateList(LVS_REPORT, 0, SubclassNone);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    ok(Paints == 1, "An unbuffered list painted %u times\n", Paints);
    CheckContents("unbuffered", One);
    DestroyWindow(List);

    CreateList(LVS_REPORT | LVS_NOCOLUMNHEADER, LVS_EX_DOUBLEBUFFER, SubclassPrintPaint);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    CheckContents("painted by a subclass", One);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    CheckContents("painted by a subclass again", 2 * One);
    DestroyWindow(List);

    CreateList(LVS_REPORT, LVS_EX_DOUBLEBUFFER, SubclassSwallowPaint);
    SendMessageW(List, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), 0);
    ok(Paints != 0 && Paints <= 2, "The subclass got %u paint messages\n", Paints);
    Mode = SubclassNone;
    InvalidateRect(List, NULL, TRUE);
    CheckContents("paint swallowed by a subclass", One);
    DestroyWindow(List);
}

START_TEST(ListViewScrollPaint)
{
    INITCOMMONCONTROLSEX Init = { sizeof(Init), ICC_LISTVIEW_CLASSES };
    WNDCLASSW Class = { 0 };

    InitCommonControlsEx(&Init);
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetSysColorBrush(COLOR_INFOBK);
    Class.lpszClassName = L"ListViewScrollPaint";
    RegisterClassW(&Class);
    SetCursorPos(LIST_WIDTH + 200, LIST_HEIGHT + 200);
    Parent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0,
                             LIST_WIDTH, LIST_HEIGHT, NULL, NULL, Class.hInstance, NULL);
    ok(Parent != NULL, "CreateWindowExW failed: %lu\n", GetLastError());

    TestTotals();
    TestMerge();
    TestTogether();
    TestOtherPaints();
    DestroyWindow(Parent);
}
