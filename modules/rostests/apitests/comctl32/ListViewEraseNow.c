/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a double-buffered icon view shows the background of its parent as soon as it is erased
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

#define LIST_WIDTH  400
#define LIST_HEIGHT 300
#define ITEM_COUNT  3
#define MARKER      RGB(255, 0, 255)
#define BACKGROUND  RGB(0, 128, 64)

static HWND List;
static UINT ParentOnScreen;
static UINT ParentInBuffer;
static UINT ItemsPainted;
static LRESULT DrawResult;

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

        if (Draw->nmcd.dwDrawStage == CDDS_PREPAINT)
        {
            ItemsPainted++;
            return DrawResult;
        }
        return CDRF_DODEFAULT;
    }
    if (Message == WM_PRINTCLIENT && (lParam & PRF_ERASEBKGND))
    {
        RECT Rect = { 0, 0, LIST_WIDTH, LIST_HEIGHT };
        HBRUSH Brush = CreateSolidBrush(BACKGROUND);

        FillRect((HDC)wParam, &Rect, Brush);
        DeleteObject(Brush);
        if (GetObjectType((HDC)wParam) == OBJ_MEMDC)
            ParentInBuffer++;
        else
            ParentOnScreen++;
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static
VOID
FillClient(VOID)
{
    HDC Client = GetDC(List);
    HBRUSH Brush = CreateSolidBrush(MARKER);
    RECT Rect;

    GetClientRect(List, &Rect);
    FillRect(Client, &Rect, Brush);
    DeleteObject(Brush);
    ReleaseDC(List, Client);
    ParentOnScreen = ParentInBuffer = ItemsPainted = 0;
}

static
LONG
CountPixels(
    _In_ COLORREF Color,
    _In_ const RECT *Rect)
{
    HDC Client = GetDC(List);
    LONG Count = 0;

    for (LONG y = Rect->top; y < Rect->bottom; y += 3)
        for (LONG x = Rect->left; x < Rect->right; x += 3)
            Count += GetPixel(Client, x, y) == Color;
    ReleaseDC(List, Client);
    return Count;
}

static
LONG
CountAll(
    _In_ const RECT *Rect)
{
    return ((Rect->right - Rect->left + 2) / 3) * ((Rect->bottom - Rect->top + 2) / 3);
}

static
VOID
CreateList(
    _In_ HWND Parent)
{
    LVITEMW Item = { LVIF_TEXT };
    WCHAR Text[32];

    List = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_ICON | LVS_SHOWSELALWAYS,
                           0, 0, LIST_WIDTH, LIST_HEIGHT, Parent, NULL, NULL, NULL);
    ok(List != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    SendMessageW(List, LVM_SETBKCOLOR, 0, CLR_NONE);
    SendMessageW(List, LVM_SETTEXTBKCOLOR, 0, CLR_NONE);
    SendMessageW(List, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_DOUBLEBUFFER | LVS_EX_TRANSPARENTBKGND,
                 LVS_EX_DOUBLEBUFFER | LVS_EX_TRANSPARENTBKGND);
    for (INT i = 0; i < ITEM_COUNT; i++)
    {
        Item.iItem = i;
        Item.pszText = Text;
        wsprintfW(Text, L"Item %d", i);
        SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
    }
    UpdateWindow(List);
}

static
VOID
TestEraseNow(VOID)
{
    RECT Empty = { 20, 200, LIST_WIDTH - 20, LIST_HEIGHT - 20 }, Whole = { 0, 0, LIST_WIDTH, LIST_HEIGHT };
    RECT Item = { LVIR_LABEL }, Update;
    LONG Left;

    ok(SendMessageW(List, LVM_GETITEMRECT, 1, (LPARAM)&Item), "LVM_GETITEMRECT failed\n");
    ok(Item.bottom < Empty.top, "The items reach down to %ld\n", Item.bottom);

    FillClient();
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ERASENOW);
    Left = CountPixels(MARKER, &Empty);
    ok(Left == 0, "%ld of %ld pixels away from the items show the old contents\n", Left, CountAll(&Empty));
    ok(CountPixels(BACKGROUND, &Empty) == CountAll(&Empty), "The background of the parent is not there\n");
    ok(CountPixels(MARKER, &Item) == CountAll(&Item), "The label was erased before it could be drawn\n");
    ok(ItemsPainted == 0, "The list was painted\n");
    ok(GetUpdateRect(List, &Update, FALSE), "The items are not left to paint\n");
    ok(Update.bottom < Empty.top, "The area to paint reaches down to %ld\n", Update.bottom);

    ParentOnScreen = 0;
    UpdateWindow(List);
    ok(ItemsPainted == 1, "The list was painted %u times\n", ItemsPainted);
    ok(ParentOnScreen == 0, "The parent painted on the screen %u times for the items\n", ParentOnScreen);
    ok(ParentInBuffer == 1, "The parent painted in the buffer %u times\n", ParentInBuffer);
    ok(CountPixels(MARKER, &Whole) == 0, "%ld pixels show the old contents\n", CountPixels(MARKER, &Whole));
    ok(CountPixels(BACKGROUND, &Item) != CountAll(&Item), "The label is not there\n");
}

static
VOID
TestEraseAwayFromItems(VOID)
{
    RECT Rect = { 60, 200, 180, 260 }, Beside = { 200, 200, 300, 260 };

    FillClient();
    RedrawWindow(List, &Rect, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ERASENOW);
    ok(CountPixels(BACKGROUND, &Rect) == CountAll(&Rect), "The background of the parent is not there\n");
    ok(CountPixels(MARKER, &Beside) == CountAll(&Beside), "More than the rectangle was erased\n");
    ok(!GetUpdateRect(List, NULL, FALSE), "There is something left to paint\n");

    InvalidateRect(List, &Beside, FALSE);
    UpdateWindow(List);
    ok(CountPixels(MARKER, &Beside) == CountAll(&Beside), "A paint without an erase erased\n");
}

static
VOID
TestPaint(VOID)
{
    RECT Whole = { 0, 0, LIST_WIDTH, LIST_HEIGHT };

    FillClient();
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    ok(ParentOnScreen == 0, "The parent painted on the screen %u times\n", ParentOnScreen);
    ok(ParentInBuffer == 1, "The parent painted in the buffer %u times\n", ParentInBuffer);
    ok(CountPixels(MARKER, &Whole) == 0, "%ld pixels show the old contents\n", CountPixels(MARKER, &Whole));
}

static
VOID
TestCustomDraw(VOID)
{
    RECT Whole = { 0, 0, LIST_WIDTH, LIST_HEIGHT }, Client, Update;

    GetClientRect(List, &Client);
    DrawResult = CDRF_NOTIFYPOSTPAINT;
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    FillClient();
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ERASENOW);
    ok(GetUpdateRect(List, &Update, FALSE) && EqualRect(&Update, &Client),
       "The parent can not draw over the whole list: %s\n", wine_dbgstr_rect(&Update));
    UpdateWindow(List);
    ok(CountPixels(MARKER, &Whole) == 0, "%ld pixels show the old contents\n", CountPixels(MARKER, &Whole));
    DrawResult = CDRF_DODEFAULT;
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
}

static
BOOL
IsComposited(VOID)
{
    HMODULE Module = LoadLibraryW(L"dwmapi.dll");
    HRESULT (WINAPI *IsEnabled)(BOOL *) = Module ? (void *)GetProcAddress(Module, "DwmIsCompositionEnabled") : NULL;
    BOOL Enabled = FALSE;

    if (IsEnabled && FAILED(IsEnabled(&Enabled)))
        Enabled = FALSE;
    if (Module)
        FreeLibrary(Module);
    return Enabled;
}

START_TEST(ListViewEraseNow)
{
    INITCOMMONCONTROLSEX Init = { sizeof(Init), ICC_LISTVIEW_CLASSES };
    WNDCLASSW Class = { 0 };
    HWND Parent;

    InitCommonControlsEx(&Init);
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ListViewEraseNow";
    RegisterClassW(&Class);
    Parent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
                             0, 0, LIST_WIDTH, LIST_HEIGHT, NULL, NULL, Class.hInstance, NULL);
    ok(Parent != NULL, "CreateWindowExW failed: %lu\n", GetLastError());

    CreateList(Parent);
    TestPaint();
    if (IsComposited())
    {
        skip("A window that moves away does not uncover the list on a composited desktop\n");
        DestroyWindow(Parent);
        return;
    }
    TestEraseNow();
    TestEraseAwayFromItems();
    TestCustomDraw();
    TestEraseNow();
    DestroyWindow(Parent);
}
