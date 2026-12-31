/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a double-buffered list view shows what an unbuffered one shows and buffers only what it paints
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

#define LIST_WIDTH  260
#define LIST_HEIGHT 201
#define ITEM_COUNT  60
#define MARKER      RGB(255, 0, 255)

typedef struct _PAINTED
{
    UINT Items;
    UINT SubItems;
    UINT OnScreen;
    LONG BufferArea;
    UINT ParentOnScreen;
    UINT ParentInBuffer;
} PAINTED;

static HWND Lists[2];
static PAINTED Painted[2];
static UINT Painting;

static
LRESULT
CALLBACK
ParentProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (Message == WM_NOTIFY && ((NMHDR *)lParam)->code == NM_CUSTOMDRAW)
    {
        NMLVCUSTOMDRAW *Draw = (NMLVCUSTOMDRAW *)lParam;
        PAINTED *Count;
        BITMAP Bitmap;

        if (Draw->nmcd.hdr.hwndFrom != Lists[0] && Draw->nmcd.hdr.hwndFrom != Lists[1])
            return CDRF_DODEFAULT;

        Count = &Painted[Draw->nmcd.hdr.hwndFrom == Lists[1]];
        switch (Draw->nmcd.dwDrawStage)
        {
            case CDDS_PREPAINT:
                if (GetObjectType(Draw->nmcd.hdc) != OBJ_MEMDC)
                    Count->OnScreen++;
                else if (GetObjectW(GetCurrentObject(Draw->nmcd.hdc, OBJ_BITMAP), sizeof(Bitmap), &Bitmap))
                    Count->BufferArea = max(Count->BufferArea, Bitmap.bmWidth * Bitmap.bmHeight);
                return CDRF_NOTIFYITEMDRAW;
            case CDDS_ITEMPREPAINT:
                Count->Items++;
                return CDRF_NOTIFYSUBITEMDRAW;
            case CDDS_ITEMPREPAINT | CDDS_SUBITEM:
                Count->SubItems++;
                return CDRF_DODEFAULT;
        }
    }
    if (Message == WM_PRINTCLIENT && (lParam & PRF_ERASEBKGND))
    {
        RECT Rect = { 0, 0, LIST_WIDTH, LIST_HEIGHT }, Band = { 0, 150, LIST_WIDTH, 160 };

        FillRect((HDC)wParam, &Rect, GetSysColorBrush(COLOR_INFOBK));
        FillRect((HDC)wParam, &Band, GetSysColorBrush(COLOR_HIGHLIGHT));
        if (GetObjectType((HDC)wParam) == OBJ_MEMDC)
            Painted[Painting].ParentInBuffer++;
        else
            Painted[Painting].ParentOnScreen++;
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static
VOID
Capture(
    _In_ HWND List,
    _Out_writes_(LIST_WIDTH * LIST_HEIGHT) DWORD *Bits)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), LIST_WIDTH, -LIST_HEIGHT, 1, 32, BI_RGB } };
    HDC Client = GetDC(List), Memory = CreateCompatibleDC(Client);
    HBITMAP Bitmap = CreateCompatibleBitmap(Client, LIST_WIDTH, LIST_HEIGHT);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);

    PatBlt(Memory, 0, 0, LIST_WIDTH, LIST_HEIGHT, BLACKNESS);
    ok(BitBlt(Memory, 0, 0, LIST_WIDTH, LIST_HEIGHT, Client, 0, 0, SRCCOPY), "BitBlt failed: %lu\n", GetLastError());
    SelectObject(Memory, Old);
    ok(GetDIBits(Memory, Bitmap, 0, LIST_HEIGHT, Bits, &Info, DIB_RGB_COLORS) == LIST_HEIGHT, "GetDIBits failed\n");
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(List, Client);
}

static
VOID
FillClient(
    _In_ COLORREF Color)
{
    for (UINT i = 0; i < ARRAYSIZE(Lists); i++)
    {
        HDC Client = GetDC(Lists[i]);
        HBRUSH Brush = CreateSolidBrush(Color);
        RECT Rect;

        GetClientRect(Lists[i], &Rect);
        FillRect(Client, &Rect, Brush);
        DeleteObject(Brush);
        ReleaseDC(Lists[i], Client);
    }
}

static
VOID
CheckSame_(
    _In_ int Line,
    _In_z_ const char *Step,
    _In_ BOOL ExpectMarker)
{
    static DWORD Bits[2][LIST_WIDTH * LIST_HEIGHT];
    LONG Different = 0, First = -1, Marked = 0, FirstMarked = -1;

    Capture(Lists[0], Bits[0]);
    Capture(Lists[1], Bits[1]);
    for (LONG i = 0; i < LIST_WIDTH * LIST_HEIGHT; i++)
    {
        if ((Bits[0][i] ^ Bits[1][i]) & 0xFFFFFF)
        {
            Different++;
            if (First < 0)
                First = i;
        }
        if ((Bits[1][i] & 0xFFFFFF) == MARKER)
        {
            Marked++;
            if (FirstMarked < 0)
                FirstMarked = i;
        }
    }
    ok_(__FILE__, Line)(Different == 0, "%s: %ld pixels differ, the first at %ld,%ld\n",
                        Step, Different, First % LIST_WIDTH, First / LIST_WIDTH);
    if (ExpectMarker)
        ok_(__FILE__, Line)(Marked != 0, "%s: the old contents are gone\n", Step);
    else
        ok_(__FILE__, Line)(Marked == 0, "%s: %ld pixels were not painted, the first at %ld,%ld\n",
                            Step, Marked, FirstMarked % LIST_WIDTH, FirstMarked / LIST_WIDTH);
}
#define CheckSame(Step, ExpectMarker) CheckSame_(__LINE__, Step, ExpectMarker)

/* The buffered list draws its background even where nothing was erased */
static
VOID
CheckNotErased_(
    _In_ int Line,
    _In_z_ const char *Step,
    _In_ const RECT *Rect)
{
    static DWORD Bits[LIST_WIDTH * LIST_HEIGHT];
    LONG Marked = 0;

    Capture(Lists[1], Bits);
    for (LONG y = Rect->top; y < Rect->bottom; y++)
    {
        for (LONG x = Rect->left; x < Rect->right; x++)
            Marked += (Bits[y * LIST_WIDTH + x] & 0xFFFFFF) == MARKER;
    }
    ok_(__FILE__, Line)(Marked == 0, "%s: the buffered list kept %ld old pixels\n", Step, Marked);
}
#define CheckNotErased(Step, Rect) CheckNotErased_(__LINE__, Step, Rect)

static
VOID
CheckPainted_(
    _In_ int Line,
    _In_z_ const char *Step,
    _In_ LONG BoxArea)
{
    ok_(__FILE__, Line)(Painted[0].OnScreen != 0, "%s: the unbuffered list did not paint\n", Step);
    ok_(__FILE__, Line)(Painted[1].OnScreen == 0, "%s: the buffered list painted on the screen\n", Step);
    ok_(__FILE__, Line)(Painted[1].BufferArea != 0 && Painted[1].BufferArea <= BoxArea,
                        "%s: a buffer of %ld pixels for an update box of %ld\n", Step, Painted[1].BufferArea, BoxArea);
    ok_(__FILE__, Line)(Painted[1].Items == Painted[0].Items, "%s: %u items painted, %u without a buffer\n",
                        Step, Painted[1].Items, Painted[0].Items);
    ok_(__FILE__, Line)(Painted[1].SubItems == Painted[0].SubItems, "%s: %u cells painted, %u without a buffer\n",
                        Step, Painted[1].SubItems, Painted[0].SubItems);
}
#define CheckPainted(Step, BoxArea) CheckPainted_(__LINE__, Step, BoxArea)

static
VOID
Send(
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    for (Painting = 0; Painting < ARRAYSIZE(Lists); Painting++)
        SendMessageW(Lists[Painting], Message, wParam, lParam);
}

static
VOID
Update(VOID)
{
    ZeroMemory(Painted, sizeof(Painted));
    for (Painting = 0; Painting < ARRAYSIZE(Lists); Painting++)
        UpdateWindow(Lists[Painting]);
}

static
VOID
CreateLists(
    _In_ HWND Parent,
    _In_ DWORD View)
{
    LVCOLUMNW Column = { LVCF_TEXT | LVCF_WIDTH };
    LVITEMW Item = { LVIF_TEXT };
    WCHAR Text[32];

    for (UINT i = 0; i < ARRAYSIZE(Lists); i++)
    {
        Lists[i] = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | LVS_SHOWSELALWAYS | View,
                                   i * (LIST_WIDTH + 10), 0, LIST_WIDTH, LIST_HEIGHT, Parent, NULL, NULL, NULL);
        ok(Lists[i] != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    }
    SendMessageW(Lists[1], LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_DOUBLEBUFFER, LVS_EX_DOUBLEBUFFER);
    ok(SendMessageW(Lists[1], LVM_GETEXTENDEDLISTVIEWSTYLE, 0, 0) & LVS_EX_DOUBLEBUFFER, "The style was not kept\n");

    for (INT i = 0; i < 3; i++)
    {
        Column.pszText = Text;
        Column.cx = 70;
        wsprintfW(Text, L"Column %d", i);
        Send(LVM_INSERTCOLUMNW, i, (LPARAM)&Column);
    }
    for (INT i = 0; i < ITEM_COUNT; i++)
    {
        Item.iItem = i;
        Item.pszText = Text;
        for (Item.iSubItem = 0; Item.iSubItem < 3; Item.iSubItem++)
        {
            wsprintfW(Text, L"%c%d %d", L'A' + i % 26, i, Item.iSubItem);
            Send(Item.iSubItem ? LVM_SETITEMTEXTW : LVM_INSERTITEMW, Item.iSubItem ? i : 0, (LPARAM)&Item);
        }
    }
    Update();
}

static
VOID
DestroyLists(VOID)
{
    DestroyWindow(Lists[0]);
    DestroyWindow(Lists[1]);
    Lists[0] = Lists[1] = NULL;
}

static
VOID
TestContents(VOID)
{
    LVITEMW Item = { LVIF_STATE };
    RECT Rect = { 30, 40, 120, 110 };

    CheckSame("first paint", FALSE);

    FillClient(MARKER);
    InvalidateRect(Lists[0], NULL, TRUE);
    InvalidateRect(Lists[1], NULL, TRUE);
    Update();
    CheckSame("whole window erased", FALSE);

    FillClient(MARKER);
    InvalidateRect(Lists[0], &Rect, TRUE);
    InvalidateRect(Lists[1], &Rect, TRUE);
    Update();
    CheckSame("one rectangle erased", TRUE);

    FillClient(MARKER);
    InvalidateRect(Lists[0], NULL, FALSE);
    InvalidateRect(Lists[1], NULL, FALSE);
    Update();
    CheckNotErased("nothing erased", &Rect);

    InvalidateRect(Lists[0], NULL, TRUE);
    InvalidateRect(Lists[1], NULL, TRUE);
    Update();

    Item.stateMask = Item.state = LVIS_SELECTED;
    Send(LVM_SETITEMSTATE, 2, (LPARAM)&Item);
    Update();
    CheckSame("item selected", FALSE);

    Send(LVM_SCROLL, 0, 40);
    Update();
    CheckSame("scrolled down", FALSE);

    Send(LVM_SCROLL, 0, -20);
    Update();
    CheckSame("scrolled up", FALSE);

    Send(LVM_SCROLL, 33, 0);
    Update();
    CheckSame("scrolled right", FALSE);

    Send(LVM_DELETEALLITEMS, 0, 0);
    FillClient(MARKER);
    InvalidateRect(Lists[0], NULL, TRUE);
    InvalidateRect(Lists[1], NULL, TRUE);
    Update();
    CheckSame("emptied", FALSE);
}

static
VOID
TestBuffer(VOID)
{
    RECT Row, Client, Corner;
    HRGN Region, Part;
    LONG Height;

    Row.left = LVIR_BOUNDS;
    ok(SendMessageW(Lists[1], LVM_GETITEMRECT, 0, (LPARAM)&Row), "LVM_GETITEMRECT failed\n");
    Height = Row.bottom - Row.top;
    GetClientRect(Lists[1], &Client);

    ZeroMemory(Painted, sizeof(Painted));
    Send(LVM_SCROLL, 0, Height);
    Update();
    ZeroMemory(Painted, sizeof(Painted));
    Send(LVM_SCROLL, 0, Height);
    UpdateWindow(Lists[0]);
    UpdateWindow(Lists[1]);
    CheckPainted("one row scrolled", Client.right * Height * 2);

    Region = CreateRectRgn(0, 150, Client.right, 150 + Height);
    Part = CreateRectRgn(75, 30, 95, 150);
    CombineRgn(Region, Region, Part, RGN_OR);
    InvalidateRgn(Lists[0], Region, TRUE);
    InvalidateRgn(Lists[1], Region, TRUE);
    Update();
    CheckPainted("two rectangles", Client.right * (120 + Height));
    CheckSame("two rectangles", FALSE);
    DeleteObject(Part);
    DeleteObject(Region);

    SetRect(&Corner, Client.right - 30, 60, Client.right - 10, 61);
    InvalidateRect(Lists[0], &Corner, TRUE);
    InvalidateRect(Lists[1], &Corner, TRUE);
    Update();
    CheckPainted("part of a row", 20);
    CheckSame("part of a row", FALSE);
}

/* A background that the parent paints goes to the buffer with the items: the screen never shows it alone */
static
VOID
TestParentBackground(VOID)
{
    RECT Rect = { 30, 60, 120, 170 };

    Send(LVM_SETBKCOLOR, 0, CLR_NONE);
    Send(LVM_SETTEXTBKCOLOR, 0, CLR_NONE);
    Send(LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_TRANSPARENTBKGND, LVS_EX_TRANSPARENTBKGND);
    FillClient(MARKER);
    ZeroMemory(Painted, sizeof(Painted));
    for (Painting = 0; Painting < ARRAYSIZE(Lists); Painting++)
        RedrawWindow(Lists[Painting], NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    ok(Painted[0].ParentOnScreen != 0, "The parent did not paint the unbuffered list\n");
    ok(Painted[1].ParentOnScreen == 0, "The parent painted on the screen %u times\n", Painted[1].ParentOnScreen);
    ok(Painted[1].ParentInBuffer == 1, "The parent painted in the buffer %u times\n", Painted[1].ParentInBuffer);
    CheckSame("parent background", FALSE);

    ZeroMemory(Painted, sizeof(Painted));
    Send(LVM_SCROLL, 0, 40);
    for (Painting = 0; Painting < ARRAYSIZE(Lists); Painting++)
        UpdateWindow(Lists[Painting]);
    ok(Painted[0].ParentOnScreen != 0, "The parent did not paint the scrolled unbuffered list\n");
    ok(Painted[1].ParentOnScreen == 0, "The parent painted on the screen %u times for a scroll\n", Painted[1].ParentOnScreen);
    ok(Painted[1].ParentInBuffer == 1, "The parent painted in the buffer %u times for a scroll\n", Painted[1].ParentInBuffer);
    CheckSame("parent background scrolled", FALSE);

    FillClient(MARKER);
    InvalidateRect(Lists[0], &Rect, TRUE);
    InvalidateRect(Lists[1], &Rect, TRUE);
    Update();
    CheckSame("parent background in one rectangle", TRUE);

    FillClient(MARKER);
    InvalidateRect(Lists[0], &Rect, FALSE);
    InvalidateRect(Lists[1], &Rect, FALSE);
    Update();
    ok(Painted[0].ParentOnScreen == 0, "The parent painted the unbuffered list without an erase\n");
    ok(Painted[1].ParentOnScreen == 0, "The parent painted on the screen without an erase\n");
    ok(Painted[1].ParentInBuffer == 1, "The parent painted in the buffer %u times without an erase\n", Painted[1].ParentInBuffer);
    CheckNotErased("parent background not erased", &Rect);
}

static
VOID
TestPrint(VOID)
{
    HDC Client = GetDC(Lists[0]);
    HDC Memory = CreateCompatibleDC(Client);
    HBITMAP Bitmap = CreateCompatibleBitmap(Client, 2 * LIST_WIDTH, LIST_HEIGHT);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    LONG Different = 0, Ink = 0;

    PatBlt(Memory, 0, 0, 2 * LIST_WIDTH, LIST_HEIGHT, WHITENESS);
    SendMessageW(Lists[0], WM_PRINTCLIENT, (WPARAM)Memory, PRF_CLIENT);
    SetViewportOrgEx(Memory, LIST_WIDTH, 0, NULL);
    SendMessageW(Lists[1], WM_PRINTCLIENT, (WPARAM)Memory, PRF_CLIENT);
    SetViewportOrgEx(Memory, 0, 0, NULL);
    for (INT y = 40; y < 100; y++)
    {
        for (INT x = 0; x < 100; x++)
        {
            COLORREF Plain = GetPixel(Memory, x, y);

            Ink += Plain != RGB(255, 255, 255);
            Different += Plain != GetPixel(Memory, LIST_WIDTH + x, y);
        }
    }
    ok(Ink != 0, "Nothing was printed\n");
    ok(Different == 0, "%ld printed pixels differ\n", Different);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(Lists[0], Client);
}

START_TEST(ListViewDoubleBuffer)
{
    static const struct
    {
        const char *Name;
        DWORD Style;
    } Views[] =
    {
        { "icons", LVS_ICON },
        { "small icons", LVS_SMALLICON },
        { "list", LVS_LIST },
        { "details", LVS_REPORT },
        { "details without a header", LVS_REPORT | LVS_NOCOLUMNHEADER },
    };
    INITCOMMONCONTROLSEX Init = { sizeof(Init), ICC_LISTVIEW_CLASSES };
    WNDCLASSW Class = { 0 };
    HWND Parent;

    InitCommonControlsEx(&Init);
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ListViewDoubleBuffer";
    RegisterClassW(&Class);
    Parent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
                             0, 0, 2 * LIST_WIDTH + 10, LIST_HEIGHT, NULL, NULL, Class.hInstance, NULL);
    ok(Parent != NULL, "CreateWindowExW failed: %lu\n", GetLastError());

    for (UINT i = 0; i < ARRAYSIZE(Views); i++)
    {
        winetest_push_context("%s", Views[i].Name);
        CreateLists(Parent, Views[i].Style);
        TestContents();
        DestroyLists();
        winetest_pop_context();
    }

    CreateLists(Parent, LVS_REPORT);
    TestBuffer();
    TestPrint();
    DestroyLists();
    CreateLists(Parent, LVS_REPORT);
    TestParentBackground();
    DestroyLists();
    DestroyWindow(Parent);
}
