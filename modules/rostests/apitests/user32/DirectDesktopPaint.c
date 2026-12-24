/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests what the windows below a popup paint, and what the screen shows once the popup is gone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define COLOR_LOWER  RGB(200, 40, 40)
#define COLOR_MIDDLE RGB(40, 200, 40)
#define COLOR_POPUP  RGB(40, 40, 200)
#define COLOR_FRESH  RGB(200, 200, 40)
#define COLOR_STRAY  RGB(255, 0, 255)

#define ORIGIN 100

typedef struct _WATCH
{
    HWND hwnd;
    COLORREF Color;
    int Paints;
    int Erases;
} WATCH;

static WATCH Lower, Middle;
static HRESULT (WINAPI *pDwmFlush)(void);

static LRESULT CALLBACK
WndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    WATCH *Watch = hwnd == Lower.hwnd ? &Lower : hwnd == Middle.hwnd ? &Middle : NULL;
    PAINTSTRUCT Paint;
    HBRUSH Brush;
    RECT Rect;

    if (Watch && uMsg == WM_ERASEBKGND)
    {
        Watch->Erases++;
        return TRUE;
    }
    if (Watch && uMsg == WM_PAINT)
    {
        Watch->Paints++;
        BeginPaint(hwnd, &Paint);
        GetClientRect(hwnd, &Rect);
        Brush = CreateSolidBrush(Watch->Color);
        FillRect(Paint.hdc, &Rect, Brush);
        DeleteObject(Brush);
        EndPaint(hwnd, &Paint);
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static void
Settle(void)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
    GdiFlush();
    if (pDwmFlush)
    {
        pDwmFlush();
        pDwmFlush();
    }
}

static HWND
MakeWindow(const WCHAR *Class, WATCH *Watch, COLORREF Color, int x, int y, int cx, int cy, DWORD Style)
{
    HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, Class, L"", WS_POPUP | Style,
                                ORIGIN + x, ORIGIN + y, cx, cy, NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(hwnd != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Watch)
    {
        Watch->hwnd = hwnd;
        Watch->Color = Color;
    }
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    Settle();
    return hwnd;
}

static void
Hide(HWND hwnd)
{
    SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW);
}

static void
Reset(void)
{
    Settle();
    Lower.Paints = Lower.Erases = Middle.Paints = Middle.Erases = 0;
}

static void
CheckPixel(const char *Name, int x, int y, COLORREF Expected)
{
    HDC hdc = GetDC(NULL);
    COLORREF Color = GetPixel(hdc, ORIGIN + x, ORIGIN + y);

    ok(Color == Expected, "%s: the screen shows %06lx at %d,%d, expected %06lx\n", Name, Color, x, y, Expected);
    ReleaseDC(NULL, hdc);
}

static void
CloseLower(void)
{
    if (Middle.hwnd)
        DestroyWindow(Middle.hwnd);
    if (Lower.hwnd)
        DestroyWindow(Lower.hwnd);
    ZeroMemory(&Lower, sizeof(Lower));
    ZeroMemory(&Middle, sizeof(Middle));
    Settle();
}

/* A window that another one hides completely has nothing to paint when a third one above both goes away or moves */
static void
TestCovered(void)
{
    HWND Popup;

    MakeWindow(L"DirectDesktopWindow", &Lower, COLOR_LOWER, 20, 20, 200, 200, 0);
    MakeWindow(L"DirectDesktopWindow", &Middle, COLOR_MIDDLE, 0, 0, 240, 240, 0);
    Popup = MakeWindow(L"DirectDesktopPopup", NULL, 0, 60, 60, 80, 80, 0);
    CheckPixel("covered", 100, 100, COLOR_POPUP);

    Reset();
    SetWindowPos(Popup, NULL, ORIGIN + 130, ORIGIN + 130, 0, 0, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE);
    ok(!GetUpdateRect(Lower.hwnd, NULL, FALSE), "the covered window is invalid after the move\n");
    Settle();
    ok(Lower.Paints == 0, "%d WM_PAINT to the covered window after the move\n", Lower.Paints);
    CheckPixel("moved", 80, 80, COLOR_MIDDLE);
    CheckPixel("moved", 200, 200, COLOR_POPUP);

    Reset();
    Hide(Popup);
    ok(!GetUpdateRect(Lower.hwnd, NULL, FALSE), "the covered window is invalid after the hide\n");
    Settle();
    ok(Lower.Paints == 0, "%d WM_PAINT to the covered window after the hide\n", Lower.Paints);
    CheckPixel("hidden", 200, 200, COLOR_MIDDLE);

    /* The one that covers it leaves, so now it has to be painted */
    Reset();
    Hide(Middle.hwnd);
    Settle();
    CheckPixel("uncovered", 100, 100, COLOR_LOWER);

    DestroyWindow(Popup);
    CloseLower();
}

/* A region leaves a hole in the window that covers, and what shows through the hole does need the paint */
static void
TestCoveredWithHole(void)
{
    HWND Popup;
    HRGN Region = CreateRectRgn(0, 0, 240, 240), Hole = CreateRectRgn(90, 90, 110, 110);

    MakeWindow(L"DirectDesktopWindow", &Lower, COLOR_LOWER, 20, 20, 200, 200, 0);
    MakeWindow(L"DirectDesktopWindow", &Middle, COLOR_MIDDLE, 0, 0, 240, 240, 0);
    CombineRgn(Region, Region, Hole, RGN_DIFF);
    DeleteObject(Hole);
    SetWindowRgn(Middle.hwnd, Region, TRUE);
    Settle();
    CheckPixel("hole", 100, 100, COLOR_LOWER);

    Popup = MakeWindow(L"DirectDesktopPopup", NULL, 0, 60, 60, 80, 80, 0);
    CheckPixel("hole", 100, 100, COLOR_POPUP);
    Hide(Popup);
    Settle();
    CheckPixel("hole", 100, 100, COLOR_LOWER);
    CheckPixel("hole", 70, 70, COLOR_MIDDLE);

    DestroyWindow(Popup);
    CloseLower();
}

/* Documented for CS_SAVEBITS: the system restores the obscured image and sends no WM_PAINT for it */
static void
TestSavedBits(void)
{
    HWND Popup, Other;
    HBRUSH Brush = CreateSolidBrush(COLOR_FRESH);
    RECT Rect = { 80, 80, 120, 120 };
    HDC hdc;
    int i;

    MakeWindow(L"DirectDesktopWindow", &Lower, COLOR_LOWER, 0, 0, 240, 240, 0);

    for (i = 0; i < 2; i++)
    {
        Popup = MakeWindow(L"DirectDesktopSaveBits", NULL, 0, 60, 60, 80, 80, 0);
        CheckPixel("saved", 100, 100, COLOR_POPUP);
        Reset();
        if (i)
            DestroyWindow(Popup);
        else
            Hide(Popup);
        ok(!GetUpdateRect(Lower.hwnd, NULL, FALSE), "the obscured window is invalid, pass %d\n", i);
        Settle();
        ok(Lower.Paints == 0 && Lower.Erases == 0, "%d WM_PAINT and %d WM_ERASEBKGND to the obscured window, pass %d\n",
           Lower.Paints, Lower.Erases, i);
        CheckPixel("restored", 61, 61, COLOR_LOWER);
        CheckPixel("restored", 100, 100, COLOR_LOWER);
        CheckPixel("restored", 139, 139, COLOR_LOWER);
        if (!i)
            DestroyWindow(Popup);
    }

    /* What is painted while the popup obscures it must not be lost */
    Popup = MakeWindow(L"DirectDesktopSaveBits", NULL, 0, 60, 60, 80, 80, 0);
    Lower.Color = COLOR_FRESH;
    InvalidateRect(Lower.hwnd, &Rect, TRUE);
    UpdateWindow(Lower.hwnd);
    CheckPixel("painted below", 100, 100, COLOR_POPUP);
    Lower.Color = COLOR_FRESH;
    Hide(Popup);
    Settle();
    CheckPixel("painted below", 100, 100, COLOR_FRESH);
    DestroyWindow(Popup);
    Lower.Color = COLOR_LOWER;
    InvalidateRect(Lower.hwnd, NULL, TRUE);
    Settle();

    /* The same outside WM_PAINT, with a DC taken before and one taken after the popup is shown */
    for (i = 0; i < 2; i++)
    {
        hdc = i ? GetDC(Lower.hwnd) : NULL;
        Popup = MakeWindow(L"DirectDesktopSaveBits", NULL, 0, 60, 60, 80, 80, 0);
        if (!hdc)
            hdc = GetDC(Lower.hwnd);
        FillRect(hdc, &Rect, Brush);
        ReleaseDC(Lower.hwnd, hdc);
        Lower.Color = COLOR_FRESH;
        Settle();
        CheckPixel("drawn below", 100, 100, COLOR_POPUP);
        Hide(Popup);
        Settle();
        CheckPixel("drawn below", 100, 100, COLOR_FRESH);
        DestroyWindow(Popup);
        Lower.Color = COLOR_LOWER;
        InvalidateRect(Lower.hwnd, NULL, TRUE);
        Settle();
    }

    /* A window that comes in between or leaves changes the image too */
    Popup = MakeWindow(L"DirectDesktopSaveBits", NULL, 0, 60, 60, 80, 80, 0);
    Other = MakeWindow(L"DirectDesktopWindow", &Middle, COLOR_MIDDLE, 90, 90, 100, 100, 0);
    SetWindowPos(Other, Popup, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
    Settle();
    CheckPixel("window in between", 70, 70, COLOR_POPUP);
    CheckPixel("window in between", 100, 100, COLOR_POPUP);
    Hide(Popup);
    Settle();
    CheckPixel("window in between", 70, 70, COLOR_LOWER);
    CheckPixel("window in between", 100, 100, COLOR_MIDDLE);
    CheckPixel("window in between", 180, 180, COLOR_MIDDLE);
    SetWindowPos(Popup, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    Settle();
    Hide(Other);
    Settle();
    CheckPixel("window left", 100, 100, COLOR_POPUP);
    Hide(Popup);
    Settle();
    CheckPixel("window left", 100, 100, COLOR_LOWER);

    /* So does the popup itself, when it moves or when another one is above it */
    SetWindowPos(Popup, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    Settle();
    SetWindowPos(Popup, NULL, ORIGIN + 20, ORIGIN + 20, 0, 0, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE);
    Settle();
    CheckPixel("moved popup", 130, 130, COLOR_LOWER);
    CheckPixel("moved popup", 30, 30, COLOR_POPUP);
    SetWindowPos(Other, HWND_TOPMOST, ORIGIN + 60, ORIGIN + 60, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_SHOWWINDOW);
    Settle();
    Hide(Popup);
    Settle();
    CheckPixel("window above", 30, 30, COLOR_LOWER);
    CheckPixel("window above", 90, 90, COLOR_MIDDLE);

    DestroyWindow(Popup);
    DeleteObject(Brush);
    CloseLower();
}

static void
TestSavedBitsBelowMoves(void)
{
    HWND Popup;

    MakeWindow(L"DirectDesktopWindow", &Lower, COLOR_LOWER, 0, 0, 240, 240, 0);
    MakeWindow(L"DirectDesktopWindow", &Middle, COLOR_MIDDLE, 80, 80, 40, 40, 0);
    Popup = MakeWindow(L"DirectDesktopSaveBits", NULL, 0, 60, 60, 80, 80, 0);
    SetWindowPos(Middle.hwnd, NULL, ORIGIN + 160, ORIGIN + 160, 0, 0, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE);
    Settle();
    CheckPixel("moved below", 100, 100, COLOR_POPUP);
    CheckPixel("moved below", 170, 170, COLOR_MIDDLE);
    Hide(Popup);
    Settle();
    CheckPixel("moved below", 100, 100, COLOR_LOWER);
    CheckPixel("moved below", 170, 170, COLOR_MIDDLE);
    DestroyWindow(Popup);
    CloseLower();
}

static void
Child(const char *Name)
{
    HANDLE Ready, Go, Done;
    HBRUSH Brush;
    HWND hwnd;
    RECT Rect;
    char Buffer[80];
    HDC hdc;

    sprintf(Buffer, "%s-ready", Name);
    Ready = OpenEventA(EVENT_ALL_ACCESS, FALSE, Buffer);
    sprintf(Buffer, "%s-go", Name);
    Go = OpenEventA(EVENT_ALL_ACCESS, FALSE, Buffer);
    sprintf(Buffer, "%s-done", Name);
    Done = OpenEventA(EVENT_ALL_ACCESS, FALSE, Buffer);
    if (!Ready || !Go || !Done)
        return;
    hwnd = MakeWindow(L"DirectDesktopOwnDc", NULL, 0, 0, 0, 240, 240, 0);
    hdc = GetDC(hwnd);
    GetClientRect(hwnd, &Rect);
    Brush = CreateSolidBrush(COLOR_LOWER);
    FillRect(hdc, &Rect, Brush);
    DeleteObject(Brush);
    Settle();
    SetEvent(Ready);

    WaitForSingleObject(Go, INFINITE);
    Brush = CreateSolidBrush(COLOR_STRAY);
    FillRect(hdc, &Rect, Brush);
    DeleteObject(Brush);
    GdiFlush();
    SetEvent(Done);

    WaitForSingleObject(Go, INFINITE);
    ReleaseDC(hwnd, hdc);
    DestroyWindow(hwnd);
}

/* A DC that another process holds follows the windows that come above it */
static void
TestHeldDc(const char *Program)
{
    char Name[40], Buffer[MAX_PATH + 80];
    PROCESS_INFORMATION Process;
    STARTUPINFOA Startup = { sizeof(Startup) };
    HANDLE Ready, Go, Done, Wait[2];
    HWND Popup;

    sprintf(Name, "DirectDesktopPaint%lx", GetCurrentProcessId());
    sprintf(Buffer, "%s-ready", Name);
    Ready = CreateEventA(NULL, FALSE, FALSE, Buffer);
    sprintf(Buffer, "%s-go", Name);
    Go = CreateEventA(NULL, FALSE, FALSE, Buffer);
    sprintf(Buffer, "%s-done", Name);
    Done = CreateEventA(NULL, FALSE, FALSE, Buffer);
    sprintf(Buffer, "\"%s\" DirectDesktopPaint %s", Program, Name);
    if (!CreateProcessA(NULL, Buffer, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessA failed, error %lu\n", GetLastError());
        return;
    }
    Wait[0] = Ready;
    Wait[1] = Process.hProcess;
    ok(WaitForMultipleObjects(2, Wait, FALSE, INFINITE) == WAIT_OBJECT_0, "the other process ended early\n");
    CheckPixel("other process", 20, 20, COLOR_LOWER);

    Popup = MakeWindow(L"DirectDesktopPopup", NULL, 0, 60, 60, 80, 80, 0);
    CheckPixel("other process", 100, 100, COLOR_POPUP);
    SetEvent(Go);
    Wait[0] = Done;
    ok(WaitForMultipleObjects(2, Wait, FALSE, INFINITE) == WAIT_OBJECT_0, "the other process ended early\n");
    Settle();
    CheckPixel("other process", 20, 20, COLOR_STRAY);
    CheckPixel("other process", 100, 100, COLOR_POPUP);

    SetEvent(Go);
    WaitForSingleObject(Process.hProcess, INFINITE);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CloseHandle(Ready);
    CloseHandle(Go);
    CloseHandle(Done);
    DestroyWindow(Popup);
    Settle();
}

/* A child window that paints validates only its own shape in a parent that does not clip it */
static void
TestChildWithRegion(void)
{
    HWND Parent, Child;
    HRGN Region;
    RECT Box;

    Parent = MakeWindow(L"DirectDesktopWindow", &Lower, COLOR_LOWER, 0, 0, 200, 200, 0);
    if (!Parent)
        return;
    Child = CreateWindowExW(0, L"DirectDesktopWindow", L"", WS_CHILD | WS_VISIBLE, 100, 100, 100, 100, Parent, NULL,
                            GetModuleHandleW(NULL), NULL);
    ok(Child != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    ok(SetWindowRgn(Child, CreateRectRgn(0, 0, 40, 40), TRUE), "SetWindowRgn failed\n");
    Settle();

    Middle.hwnd = Child;
    Middle.Color = COLOR_MIDDLE;
    InvalidateRect(Parent, NULL, FALSE);
    InvalidateRect(Child, NULL, FALSE);
    UpdateWindow(Child);
    Region = CreateRectRgn(0, 0, 0, 0);
    ok(GetUpdateRgn(Parent, Region, FALSE) == COMPLEXREGION, "the update region of the parent is not complex\n");
    ok(!PtInRegion(Region, 120, 120), "the parent is invalid beneath the child that has painted\n");
    ok(PtInRegion(Region, 160, 160), "the parent is valid outside the region of the child\n");
    ok(PtInRegion(Region, 20, 20), "the parent is valid beside the child\n");
    GetRgnBox(Region, &Box);
    ok(EqualRect(&Box, &(RECT){0, 0, 200, 200}), "the update region of the parent spans %s\n", wine_dbgstr_rect(&Box));
    DeleteObject(Region);
    Middle.hwnd = NULL;
    DestroyWindow(Parent);
    Lower.hwnd = NULL;
}
#define MOVED_CX 260
#define MOVED_CY 140

static HWND Moved;

static DWORD
PatternPixel(int x, int y)
{
    return (x & 0xFF) << 16 | (y & 0xFF) << 8 | ((x ^ y) & 0x3F) << 2 | x >> 8;
}

static void
PatternInfo(BITMAPINFO *Info)
{
    ZeroMemory(Info, sizeof(*Info));
    Info->bmiHeader.biSize = sizeof(Info->bmiHeader);
    Info->bmiHeader.biWidth = MOVED_CX;
    Info->bmiHeader.biHeight = -MOVED_CY;
    Info->bmiHeader.biPlanes = 1;
    Info->bmiHeader.biBitCount = 32;
}

static LRESULT CALLBACK
MovedProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    static DWORD Bits[MOVED_CX * MOVED_CY];
    PAINTSTRUCT Paint;
    BITMAPINFO Info;
    int i;

    if (uMsg == WM_PAINT)
    {
        for (i = 0; i < MOVED_CX * MOVED_CY; i++)
            Bits[i] = PatternPixel(i % MOVED_CX, i / MOVED_CX);
        PatternInfo(&Info);
        BeginPaint(hwnd, &Paint);
        SetDIBitsToDevice(Paint.hdc, 0, 0, MOVED_CX, MOVED_CY, 0, 0, 0, MOVED_CY, Bits, &Info, DIB_RGB_COLORS);
        EndPaint(hwnd, &Paint);
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static BOOL
CheckMoved(const char *Name, int Step)
{
    DWORD *Bits;
    BITMAPINFO Info;
    HDC hdc = GetDC(NULL), hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hbm;
    POINT Origin = { 0, 0 };
    int x, y, Bad = 0, FirstX = 0, FirstY = 0;

    PatternInfo(&Info);
    hbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    SelectObject(hdcMem, hbm);
    ClientToScreen(Moved, &Origin);
    BitBlt(hdcMem, 0, 0, MOVED_CX, MOVED_CY, hdc, Origin.x, Origin.y, SRCCOPY);
    GdiFlush();
    for (y = max(0, -Origin.y); y < MOVED_CY && y + Origin.y < GetSystemMetrics(SM_CYSCREEN); y++)
    {
        for (x = max(0, -Origin.x); x < MOVED_CX && x + Origin.x < GetSystemMetrics(SM_CXSCREEN); x++)
        {
            if (((Bits[y * MOVED_CX + x] ^ PatternPixel(x, y)) & 0xFFFFFF) && Bad++ == 0)
            {
                FirstX = x;
                FirstY = y;
            }
        }
    }
    ok(Bad == 0, "%s %d: %d pixels are wrong with the window at %ld,%ld, the first at %d,%d shows %06lx\n",
       Name, Step, Bad, Origin.x, Origin.y, FirstX, FirstY, Bits[FirstY * MOVED_CX + FirstX] & 0xFFFFFF);
    DeleteDC(hdcMem);
    DeleteObject(hbm);
    ReleaseDC(NULL, hdc);
    return Bad == 0;
}

static void
TestMovedContent(DWORD Style)
{
    static const POINT Steps[] =
    {
        { 4, 2 }, { 4, 2 }, { -7, -5 }, { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, { 60, 30 }, { -6, 4 }, { 6, -4 },
        { -120, -20 }, { -70, 3 }, { -40, -3 }, { 9, 6 }, { 37, -8 }, { 90, 60 }, { -3, -110 }, { -5, -60 }, { 2, 40 }, { 8, 90 },
    };
    RECT Rect = { 0, 0, MOVED_CX, MOVED_CY };
    int i;

    AdjustWindowRect(&Rect, Style, FALSE);
    Moved = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DirectDesktopMoved", L"", Style, ORIGIN, ORIGIN,
                            Rect.right - Rect.left, Rect.bottom - Rect.top, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Moved != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    ShowWindow(Moved, SW_SHOWNOACTIVATE);
    Settle();
    CheckMoved("shown", 0);
    for (i = 0; i < 2 * (int)ARRAYSIZE(Steps); i++)
    {
        GetWindowRect(Moved, &Rect);
        SetWindowPos(Moved, NULL, Rect.left + Steps[i % ARRAYSIZE(Steps)].x, Rect.top + Steps[i % ARRAYSIZE(Steps)].y, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | (i >= (int)ARRAYSIZE(Steps) ? SWP_DEFERERASE : 0));
        if (i % 3 != 1)
        {
            Settle();
            CheckMoved("move", i);
        }
    }
    Settle();
    CheckMoved("last move", i);
    DestroyWindow(Moved);
    Settle();
}

static DWORD WINAPI
DragThread(PVOID Parameter)
{
    int i;

    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    for (i = 0; i < 400; i++)
        mouse_event(MOUSEEVENTF_MOVE, i % 100 < 50 ? 5 : -5, i % 40 < 20 ? 3 : -3, 0, 0);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    return 0;
}

static void
TestDraggedContent(void)
{
    RECT Rect = { 0, 0, MOVED_CX, MOVED_CY };
    HANDLE hThread;
    MSG msg;
    int Pass;

    AdjustWindowRect(&Rect, WS_OVERLAPPEDWINDOW, FALSE);
    Moved = CreateWindowExW(WS_EX_TOPMOST, L"DirectDesktopMoved", L"Drag", WS_OVERLAPPEDWINDOW | WS_VISIBLE, ORIGIN, ORIGIN,
                            Rect.right - Rect.left, Rect.bottom - Rect.top, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Moved != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    SetForegroundWindow(Moved);
    Settle();
    for (Pass = 0; Pass < 4; Pass++)
    {
        SetWindowPos(Moved, NULL, ORIGIN, ORIGIN, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        Settle();
        SetCursorPos(ORIGIN + 100, ORIGIN + 12);
        hThread = CreateThread(NULL, 0, DragThread, NULL, 0, NULL);
        while (MsgWaitForMultipleObjects(1, &hThread, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        {
            while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&msg);
        }
        CloseHandle(hThread);
        Settle();
        GetWindowRect(Moved, &Rect);
        trace("drag %d ends at %ld,%ld\n", Pass, Rect.left, Rect.top);
        CheckMoved("drag", Pass);
    }
    DestroyWindow(Moved);
    Settle();
}

START_TEST(DirectDesktopPaint)
{
    HMODULE dwmapi = LoadLibraryW(L"dwmapi.dll");
    HRESULT (WINAPI *pDwmIsCompositionEnabled)(BOOL *) =
        dwmapi ? (void *)GetProcAddress(dwmapi, "DwmIsCompositionEnabled") : NULL;
    BOOL Composed = FALSE;
    WNDCLASSW Class = { 0 };
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    Class.lpfnWndProc = WndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DirectDesktopWindow";
    RegisterClassW(&Class);
    Class.lpfnWndProc = DefWindowProcW;
    Class.lpszClassName = L"DirectDesktopOwnDc";
    Class.style = CS_OWNDC;
    RegisterClassW(&Class);
    Class.hbrBackground = CreateSolidBrush(COLOR_POPUP);
    Class.lpszClassName = L"DirectDesktopPopup";
    Class.style = 0;
    RegisterClassW(&Class);
    Class.lpszClassName = L"DirectDesktopSaveBits";
    Class.style = CS_SAVEBITS;
    RegisterClassW(&Class);

    Class.lpfnWndProc = MovedProc;
    Class.hbrBackground = NULL;
    Class.lpszClassName = L"DirectDesktopMoved";
    Class.style = 0;
    RegisterClassW(&Class);

    if (pDwmIsCompositionEnabled)
        pDwmIsCompositionEnabled(&Composed);
    if (Composed)
        pDwmFlush = (void *)GetProcAddress(dwmapi, "DwmFlush");

    if (argc >= 3)
    {
        Child(argv[2]);
        return;
    }
    trace("desktop composition is %s\n", Composed ? "on" : "off");
    TestCovered();
    TestCoveredWithHole();
    TestSavedBits();
    TestSavedBitsBelowMoves();
    TestChildWithRegion();
    TestHeldDc(argv[0]);
    TestMovedContent(WS_POPUP);
    TestMovedContent(WS_OVERLAPPEDWINDOW);
    TestDraggedContent();
}
