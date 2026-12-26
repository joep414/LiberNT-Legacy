/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the redraw of a window scroll bar whose values change
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define MAX_ROW 400
#define MAX_PIXELS 8192
#define MARKER RGB(255, 0, 255)

#define DRAG_TIMER 1
#define DRAG_END_POSITION 151

static int PaintMessages;
static BOOL Dragging;
static int DragPositions;

static LRESULT CALLBACK ScrollWndProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_PAINT || Msg == WM_NCPAINT || Msg == WM_ERASEBKGND)
        PaintMessages++;

    if (Dragging && Msg == WM_HSCROLL)
    {
        if (LOWORD(wParam) == SB_THUMBPOSITION)
        {
            SetScrollPos(Wnd, SB_HORZ, DRAG_END_POSITION, TRUE);
            DragPositions++;
        }
        return 0;
    }

    if (Msg == WM_TIMER && wParam == DRAG_TIMER)
    {
        KillTimer(Wnd, DRAG_TIMER);
        SendMessageA(Wnd, WM_CANCELMODE, 0, 0);
        return 0;
    }

    return DefWindowProcA(Wnd, Msg, wParam, lParam);
}

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageA(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&Msg);
}

static int ReadBar(HWND Wnd, int Bar, COLORREF *Row)
{
    SCROLLBARINFO Info = { sizeof(Info) };
    RECT Window;
    HDC Dc;
    int i, Count;

    if (!GetScrollBarInfo(Wnd, Bar == SB_HORZ ? OBJID_HSCROLL : OBJID_VSCROLL, &Info))
        return 0;

    GetWindowRect(Wnd, &Window);
    OffsetRect(&Info.rcScrollBar, -Window.left, -Window.top);
    Dc = GetWindowDC(Wnd);
    if (Bar == SB_HORZ)
    {
        Count = min(Info.rcScrollBar.right - Info.rcScrollBar.left, MAX_ROW);
        for (i = 0; i < Count; i++)
            Row[i] = GetPixel(Dc, Info.rcScrollBar.left + i, (Info.rcScrollBar.top + Info.rcScrollBar.bottom) / 2);
    }
    else
    {
        Count = min(Info.rcScrollBar.bottom - Info.rcScrollBar.top, MAX_ROW);
        for (i = 0; i < Count; i++)
            Row[i] = GetPixel(Dc, (Info.rcScrollBar.left + Info.rcScrollBar.right) / 2, Info.rcScrollBar.top + i);
    }
    ReleaseDC(Wnd, Dc);
    return Count;
}

static void CheckQuiet_(int Line, HWND Wnd, const char *Step)
{
    ok_(__FILE__, Line)(PaintMessages == 0, "%s: %d paint messages during the call\n", Step, PaintMessages);
    ok_(__FILE__, Line)(!GetUpdateRect(Wnd, NULL, FALSE), "%s: the window has an update region\n", Step);
    Pump();
    ok_(__FILE__, Line)(PaintMessages == 0, "%s: %d paint messages afterwards\n", Step, PaintMessages);
    PaintMessages = 0;
}
#define CheckQuiet(Wnd, Step) CheckQuiet_(__LINE__, Wnd, Step)

static void SetInfo(HWND Wnd, int Bar, int Max, UINT Page, int Pos)
{
    SCROLLINFO Info = { sizeof(Info), SIF_ALL };

    Info.nMax = Max;
    Info.nPage = Page;
    Info.nPos = Pos;
    SetScrollInfo(Wnd, Bar, &Info, TRUE);
}

static BOOL GetBarPoints(HWND Wnd, int Bar, POINT *Arrows, POINT *Thumb, POINT *Track)
{
    SCROLLBARINFO Info = { sizeof(Info) };
    RECT Window;
    int Middle, i;

    if (!GetScrollBarInfo(Wnd, Bar == SB_HORZ ? OBJID_HSCROLL : OBJID_VSCROLL, &Info))
        return FALSE;
    GetWindowRect(Wnd, &Window);
    OffsetRect(&Info.rcScrollBar, -Window.left, -Window.top);
    if (Bar == SB_HORZ)
    {
        Middle = (Info.rcScrollBar.top + Info.rcScrollBar.bottom) / 2;
        Arrows[0].x = Info.rcScrollBar.left + 2;
        Arrows[1].x = Info.rcScrollBar.right - 3;
        Thumb->x = Info.rcScrollBar.left + (Info.xyThumbTop + Info.xyThumbBottom) / 2;
        Track->x = Info.rcScrollBar.right - Info.dxyLineButton - 3;
        for (i = 0; i < 2; i++)
            Arrows[i].y = Middle;
        Thumb->y = Track->y = Middle;
    }
    else
    {
        Middle = (Info.rcScrollBar.left + Info.rcScrollBar.right) / 2;
        Arrows[0].y = Info.rcScrollBar.top + 2;
        Arrows[1].y = Info.rcScrollBar.bottom - 3;
        Thumb->y = Info.rcScrollBar.top + (Info.xyThumbTop + Info.xyThumbBottom) / 2;
        Track->y = Info.rcScrollBar.bottom - Info.dxyLineButton - 3;
        for (i = 0; i < 2; i++)
            Arrows[i].x = Middle;
        Thumb->x = Track->x = Middle;
    }
    return Info.xyThumbBottom > Info.xyThumbTop;
}

static void Mark(HWND Wnd, const POINT *Points, int Count)
{
    HDC Dc = GetWindowDC(Wnd);
    int i;

    for (i = 0; i < Count; i++)
        SetPixel(Dc, Points[i].x, Points[i].y, MARKER);
    ReleaseDC(Wnd, Dc);
}

static BOOL IsMarked(HWND Wnd, const POINT *Point)
{
    HDC Dc = GetWindowDC(Wnd);
    COLORREF Color = GetPixel(Dc, Point->x, Point->y);

    ReleaseDC(Wnd, Dc);
    return Color == MARKER;
}

/* Only what the new values change is drawn */
static void TestDrawnParts(const char *Name, DWORD Style, HWND Parent, int Bar)
{
    POINT Points[4], *Arrows = Points, *Thumb = &Points[2], *Track = &Points[3];
    static COLORREF Expected[MAX_ROW], Row[MAX_ROW];
    HWND Wnd;
    int Count;

    Wnd = CreateWindowExA(0, "ScrollBarValueRedrawTest", Name, Style | WS_VISIBLE, 40, 40, 260, 220, Parent, NULL, NULL, NULL);
    ok(Wnd != NULL, "%s: CreateWindowExA failed, error %lu\n", Name, GetLastError());
    if (!Wnd)
        return;

    SetInfo(Wnd, Bar, 100000, 10000, 0);
    Pump();
    SetInfo(Wnd, Bar, 100000, 10000, 50000);
    Count = ReadBar(Wnd, Bar, Expected);
    SetInfo(Wnd, Bar, 100000, 10000, 1);
    ok(GetBarPoints(Wnd, Bar, Arrows, Thumb, Track), "%s: the bar has no thumb\n", Name);

    Mark(Wnd, Points, ARRAYSIZE(Points));
    ok(IsMarked(Wnd, &Arrows[0]) && IsMarked(Wnd, &Arrows[1]) && IsMarked(Wnd, Thumb) && IsMarked(Wnd, Track),
       "%s: the bar cannot be marked\n", Name);
    SetScrollPos(Wnd, Bar, 2, TRUE);
    ok(IsMarked(Wnd, &Arrows[0]) && IsMarked(Wnd, &Arrows[1]), "%s: the arrows were drawn for a position that moves no pixel\n", Name);
    ok(IsMarked(Wnd, Thumb) && IsMarked(Wnd, Track), "%s: the thumb and track were drawn for a position that moves no pixel\n", Name);

    SetScrollPos(Wnd, Bar, 50000, TRUE);
    ok(IsMarked(Wnd, &Arrows[0]) && IsMarked(Wnd, &Arrows[1]), "%s: the arrows were drawn for a new position\n", Name);
    ok(!IsMarked(Wnd, Thumb) && !IsMarked(Wnd, Track), "%s: the thumb or track was not drawn for a new position\n", Name);

    RedrawWindow(Wnd, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
    ok(ReadBar(Wnd, Bar, Row) == Count && !memcmp(Row, Expected, Count * sizeof(*Row)), "%s: the bar differs after a frame redraw\n", Name);

    /* The part drawn for a position set without a redraw does not count as the bar */
    SetScrollPos(Wnd, Bar, 1, TRUE);
    SetScrollPos(Wnd, Bar, 50000, FALSE);
    SetScrollPos(Wnd, Bar, 50001, TRUE);
    ok(ReadBar(Wnd, Bar, Row) == Count && !memcmp(Row, Expected, Count * sizeof(*Row)), "%s: the bar does not show a position set without a redraw\n", Name);

    EnableScrollBar(Wnd, Bar, ESB_DISABLE_LTUP);
    Pump();
    ReadBar(Wnd, Bar, Expected);
    EnableScrollBar(Wnd, Bar, ESB_ENABLE_BOTH);
    Pump();
    SetScrollPos(Wnd, Bar, 1, TRUE);
    SetScrollPos(Wnd, Bar, 50000, TRUE);
    EnableScrollBar(Wnd, Bar, ESB_DISABLE_LTUP);
    Pump();
    ok(ReadBar(Wnd, Bar, Row) == Count && !memcmp(Row, Expected, Count * sizeof(*Row)), "%s: the bar does not show a disabled arrow\n", Name);

    DestroyWindow(Wnd);
    Pump();
    PaintMessages = 0;
}

static void TestBar(const char *Name, DWORD Style, DWORD ExStyle, HWND Parent, int Bar)
{
    static COLORREF Before[MAX_ROW], After[MAX_ROW];
    SCROLLBARINFO Info = { sizeof(Info) };
    HWND Wnd;
    int Count, CountAfter, i;

    Wnd = CreateWindowExA(ExStyle, "ScrollBarValueRedrawTest", Name, Style | WS_VISIBLE, 40, 40, 260, 220, Parent, NULL, NULL, NULL);
    ok(Wnd != NULL, "%s: CreateWindowExA failed, error %lu\n", Name, GetLastError());
    if (!Wnd)
        return;

    SetInfo(Wnd, Bar, 100, 10, 0);
    Pump();
    PaintMessages = 0;
    ok((GetWindowLongA(Wnd, GWL_STYLE) & (Bar == SB_HORZ ? WS_HSCROLL : WS_VSCROLL)) != 0, "%s: the bar is not shown\n", Name);

    SetInfo(Wnd, Bar, 200, 10, 0);
    CheckQuiet(Wnd, "range");
    SetInfo(Wnd, Bar, 200, 50, 0);
    CheckQuiet(Wnd, "page");
    SetInfo(Wnd, Bar, 200, 50, 0);
    CheckQuiet(Wnd, "same values");

    Count = ReadBar(Wnd, Bar, Before);
    ok(Count > 40, "%s: the bar is %d pixels long\n", Name, Count);
    SetInfo(Wnd, Bar, 200, 50, 151);
    CountAfter = ReadBar(Wnd, Bar, After);
    ok(CountAfter == Count, "%s: the bar is %d pixels long, was %d\n", Name, CountAfter, Count);
    ok(memcmp(Before, After, Count * sizeof(COLORREF)) != 0, "%s: the bar looks the same after its position changed\n", Name);
    ok(GetScrollBarInfo(Wnd, Bar == SB_HORZ ? OBJID_HSCROLL : OBJID_VSCROLL, &Info), "%s: GetScrollBarInfo failed, error %lu\n", Name, GetLastError());
    for (i = 0; i < Count && (Before[i] == After[i] || (i >= Info.dxyLineButton && i < Count - Info.dxyLineButton)); i++);
    ok(i == Count, "%s: an arrow changed with the position: pixel %d of %d is %06lx, was %06lx, arrows of %d, thumb %d to %d\n",
       Name, i, Count, After[min(i, Count - 1)], Before[min(i, Count - 1)], Info.dxyLineButton, Info.xyThumbTop, Info.xyThumbBottom);
    CheckQuiet(Wnd, "position");

    SetScrollPos(Wnd, Bar, 0, TRUE);
    Count = ReadBar(Wnd, Bar, After);
    for (i = 0; i < Count && Before[i] == After[i]; i++);
    ok(i == Count, "%s: the bar does not look as it did at position 0: pixel %d of %d is %06lx, was %06lx\n",
       Name, i, Count, After[min(i, Count - 1)], Before[min(i, Count - 1)]);
    CheckQuiet(Wnd, "SetScrollPos");

    SetScrollRange(Wnd, Bar, 0, 400, TRUE);
    CheckQuiet(Wnd, "SetScrollRange");

    DestroyWindow(Wnd);
    Pump();
    PaintMessages = 0;
}

static int CaptureBar(HWND Wnd, int Bar, DWORD *Bits, SIZE *Size)
{
    BITMAPINFO Header = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
    SCROLLBARINFO Info = { sizeof(Info) };
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HDC Dc, Memory;
    int Lines = 0;

    if (!GetScrollBarInfo(Wnd, Bar == SB_HORZ ? OBJID_HSCROLL : OBJID_VSCROLL, &Info))
        return 0;
    Size->cx = Info.rcScrollBar.right - Info.rcScrollBar.left;
    Size->cy = Info.rcScrollBar.bottom - Info.rcScrollBar.top;
    if (Size->cx <= 0 || Size->cy <= 0 || Size->cx * Size->cy > MAX_PIXELS)
        return 0;

    Dc = GetDC(NULL);
    Memory = CreateCompatibleDC(Dc);
    Bitmap = CreateCompatibleBitmap(Dc, Size->cx, Size->cy);
    Old = SelectObject(Memory, Bitmap);
    BitBlt(Memory, 0, 0, Size->cx, Size->cy, Dc, Info.rcScrollBar.left, Info.rcScrollBar.top, SRCCOPY);
    SelectObject(Memory, Old);
    Header.bmiHeader.biWidth = Size->cx;
    Header.bmiHeader.biHeight = -Size->cy;
    Lines = GetDIBits(Memory, Bitmap, 0, Size->cy, Bits, &Header, DIB_RGB_COLORS);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Dc);
    return Lines == Size->cy ? Size->cx * Size->cy : 0;
}

/* A bar drawn for a new value looks like the bar that a frame redraw draws */
static void CheckWholeBar(const char *Name, HWND Wnd, int Bar, const char *Step, int Pos)
{
    static DWORD Before[MAX_PIXELS], After[MAX_PIXELS];
    SIZE Size = { 0 }, SizeAfter = { 0 };
    int Count, i, Different = 0, First = 0;

    Count = CaptureBar(Wnd, Bar, Before, &Size);
    RedrawWindow(Wnd, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
    ok(Count > 0 && CaptureBar(Wnd, Bar, After, &SizeAfter) == Count, "%s: %s: the bar cannot be read\n", Name, Step);
    for (i = 0; i < Count; i++)
    {
        if (!((Before[i] ^ After[i]) & 0xFFFFFF))
            continue;
        if (!Different++)
            First = i;
    }
    ok(Different == 0, "%s: %s: position %d of a bar of %ldx%ld: %d pixels differ from a frame redraw, the first at %ld,%ld: %06lx, not %06lx\n",
       Name, Step, Pos, Size.cx, Size.cy, Different, First % max(Size.cx, 1), First / max(Size.cx, 1), Before[First] & 0xFFFFFF, After[First] & 0xFFFFFF);
}

/* The two bars of a window and the corner between them keep to their own places */
static void TestBothBars(const char *Name, DWORD Style, DWORD ExStyle, HWND Parent, int Bar)
{
    static const int Positions[] = { 3, 6, 15, 21, 51, 0 };
    int Other = Bar == SB_HORZ ? SB_VERT : SB_HORZ;
    WPARAM Hit = Bar == SB_HORZ ? HTHSCROLL : HTVSCROLL;
    SCROLLBARINFO Info = { sizeof(Info) };
    POINT Arrow;
    HWND Wnd;
    int i;

    Wnd = CreateWindowExA(ExStyle, "ScrollBarValueRedrawTest", Name, Style | WS_VISIBLE, 40, 40, 260, 220, Parent, NULL, NULL, NULL);
    ok(Wnd != NULL, "%s: CreateWindowExA failed, error %lu\n", Name, GetLastError());
    if (!Wnd)
        return;

    SetInfo(Wnd, Other, 59, 9, 0);
    SetInfo(Wnd, Bar, 59, 9, 0);
    Pump();
    for (i = 0; i < ARRAYSIZE(Positions); i++)
    {
        SetScrollPos(Wnd, Bar, Positions[i], TRUE);
        CheckWholeBar(Name, Wnd, Bar, "scrolled", Positions[i]);
    }
    SetInfo(Wnd, Bar, 19, 9, 5);
    CheckWholeBar(Name, Wnd, Bar, "new range", 5);

    ok(GetScrollBarInfo(Wnd, Bar == SB_HORZ ? OBJID_HSCROLL : OBJID_VSCROLL, &Info), "%s: GetScrollBarInfo failed, error %lu\n", Name, GetLastError());
    Arrow.x = Info.rcScrollBar.left + 5;
    Arrow.y = Info.rcScrollBar.top + 5;
    SendMessageA(Wnd, WM_NCMOUSEMOVE, Hit, MAKELPARAM(Arrow.x, Arrow.y));
    SendMessageA(Wnd, WM_NCMOUSELEAVE, 0, 0);
    CheckWholeBar(Name, Wnd, Bar, "pointed at", 5);

    DestroyWindow(Wnd);
    Pump();
    PaintMessages = 0;
}

static void TestThumbDrag(void)
{
    static COLORREF AtStart[MAX_ROW], AtEnd[MAX_ROW], AfterDrag[MAX_ROW];
    SCROLLBARINFO Info = { sizeof(Info) };
    POINT Thumb, Target;
    HWND Wnd;
    int Count, Pos;

    Wnd = CreateWindowExA(WS_EX_TOPMOST, "ScrollBarValueRedrawTest", "drag", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 260, 220, NULL, NULL, NULL, NULL);
    ok(Wnd != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    if (!Wnd)
        return;

    SetInfo(Wnd, SB_HORZ, 200, 50, DRAG_END_POSITION);
    Pump();
    Count = ReadBar(Wnd, SB_HORZ, AtEnd);
    SetScrollPos(Wnd, SB_HORZ, 0, TRUE);
    Pump();
    ReadBar(Wnd, SB_HORZ, AtStart);
    ok(memcmp(AtStart, AtEnd, Count * sizeof(COLORREF)) != 0, "The bar looks the same at both ends\n");

    ok(GetScrollBarInfo(Wnd, OBJID_HSCROLL, &Info), "GetScrollBarInfo failed, error %lu\n", GetLastError());
    Thumb.x = Info.rcScrollBar.left + (Info.xyThumbTop + Info.xyThumbBottom) / 2;
    Thumb.y = (Info.rcScrollBar.top + Info.rcScrollBar.bottom) / 2;
    Target.x = Info.rcScrollBar.right + 40;
    Target.y = Thumb.y;
    ScreenToClient(Wnd, &Target);

    /* The owner sets the position only when the drag ends, and to a place of its own choice */
    PostMessageA(Wnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(Target.x, Target.y));
    PostMessageA(Wnd, WM_LBUTTONUP, 0, MAKELPARAM(Target.x, Target.y));
    SetTimer(Wnd, DRAG_TIMER, 3000, NULL);
    DragPositions = 0;
    Dragging = TRUE;
    SendMessageA(Wnd, WM_NCLBUTTONDOWN, HTHSCROLL, MAKELPARAM(Thumb.x, Thumb.y));
    Dragging = FALSE;
    KillTimer(Wnd, DRAG_TIMER);

    Pos = GetScrollPos(Wnd, SB_HORZ);
    ok(DragPositions == 1, "%d SB_THUMBPOSITION\n", DragPositions);
    ok(Pos == DRAG_END_POSITION, "Position %d after the drag\n", Pos);
    ReadBar(Wnd, SB_HORZ, AfterDrag);
    ok(memcmp(AfterDrag, AtEnd, Count * sizeof(COLORREF)) == 0, "The bar does not show the position set at the end of the drag\n");

    DestroyWindow(Wnd);
    Pump();
    PaintMessages = 0;
}

START_TEST(ScrollBarValueRedraw)
{
    WNDCLASSA Class = { 0 };
    HWND Parent;

    Class.lpfnWndProc = ScrollWndProc;
    Class.lpszClassName = "ScrollBarValueRedrawTest";
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.hInstance = GetModuleHandleA(NULL);
    ok(RegisterClassA(&Class) != 0, "RegisterClassA failed, error %lu\n", GetLastError());

    TestBar("top-level horizontal", WS_OVERLAPPEDWINDOW, WS_EX_TOPMOST, NULL, SB_HORZ);
    TestBar("top-level vertical", WS_OVERLAPPEDWINDOW, WS_EX_TOPMOST, NULL, SB_VERT);
    TestThumbDrag();

    Parent = CreateWindowExA(WS_EX_TOPMOST, "static", "parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 420, 380, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    Pump();
    TestBar("child horizontal", WS_CHILD | WS_BORDER, 0, Parent, SB_HORZ);
    TestBar("child vertical", WS_CHILD | WS_BORDER, 0, Parent, SB_VERT);
    TestDrawnParts("child horizontal parts", WS_CHILD | WS_BORDER, Parent, SB_HORZ);
    TestDrawnParts("child vertical parts", WS_CHILD | WS_BORDER, Parent, SB_VERT);
    TestBothBars("horizontal of two", WS_CHILD, 0, Parent, SB_HORZ);
    TestBothBars("vertical of two", WS_CHILD, 0, Parent, SB_VERT);
    TestBothBars("horizontal of two, border", WS_CHILD | WS_BORDER, 0, Parent, SB_HORZ);
    TestBothBars("vertical of two, border", WS_CHILD | WS_BORDER, 0, Parent, SB_VERT);
    TestBothBars("horizontal of two, mirrored", WS_CHILD, WS_EX_LAYOUTRTL, Parent, SB_HORZ);
    TestBothBars("vertical of two, mirrored", WS_CHILD, WS_EX_LAYOUTRTL, Parent, SB_VERT);
    DestroyWindow(Parent);

    UnregisterClassA("ScrollBarValueRedrawTest", GetModuleHandleA(NULL));
}
