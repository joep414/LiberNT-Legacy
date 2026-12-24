/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a moved window leaves no unpainted area in the window of another thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define PAINT_CLASS L"MoveExposedPaint"
#define MOVE_CLASS L"MoveExposedMover"
#define MOVE_STEPS 12
#define MOVE_DISTANCE 16
#define WM_ASK (WM_APP + 1)

static HWND PaintWindow, MovedWindow;
static HANDLE Ready;
static DWORD PaintTime;
static BOOL PaintAsks;
static LONG Paints, Asks, Steps, Unpainted;

static LRESULT CALLBACK
PaintProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PAINTSTRUCT Paint;

    switch (Message)
    {
        case WM_PAINT:
            Sleep(PaintTime);
            if (PaintAsks)
                SendMessageW(MovedWindow, WM_ASK, 0, 0);
            BeginPaint(Window, &Paint);
            FillRect(Paint.hdc, &Paint.rcPaint, GetStockObject(WHITE_BRUSH));
            EndPaint(Window, &Paint);
            InterlockedIncrement(&Paints);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
PaintThread(
    _In_ PVOID Parameter)
{
    MSG Message;

    PaintWindow = CreateWindowExW(WS_EX_TOPMOST, PAINT_CLASS, L"Painter", WS_POPUP | WS_VISIBLE, 40, 40, 560, 360, NULL,
                                  NULL, NULL, NULL);
    SetEvent(Ready);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return 0;
}

static LRESULT CALLBACK
MoveProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    RECT Update;
    POINT Cursor;

    switch (Message)
    {
        case WM_ASK:
            Asks++;
            return 0;
        case WM_MOVING:
            if (Steps > 0 && GetUpdateRect(PaintWindow, &Update, FALSE))
                Unpainted++;
            break;
        case WM_WINDOWPOSCHANGED:
            if (!(((WINDOWPOS *)lParam)->flags & SWP_NOMOVE) && GetCapture() == Window)
            {
                if (++Steps >= MOVE_STEPS)
                {
                    PostMessageW(Window, WM_KEYDOWN, VK_RETURN, 0);
                }
                else
                {
                    GetCursorPos(&Cursor);
                    SetCursorPos(Cursor.x + MOVE_DISTANCE, Cursor.y);
                }
            }
            break;
        case WM_TIMER:
            /* Ends a move that gets no mouse input */
            PostMessageW(Window, WM_KEYDOWN, VK_RETURN, 0);
            return 0;
        case WM_ENTERSIZEMOVE:
            GetCursorPos(&Cursor);
            SetCursorPos(Cursor.x + MOVE_DISTANCE, Cursor.y);
            break;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD
MoveOverPainter(
    _In_ DWORD Time,
    _In_ BOOL Ask)
{
    MSG Message;
    RECT Rect;
    DWORD Start;

    SetWindowPos(MovedWindow, HWND_TOPMOST, 80, 80, 0, 0, SWP_NOSIZE);
    SetForegroundWindow(MovedWindow);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    Sleep(300);
    PaintTime = Time;
    PaintAsks = Ask;
    Paints = Asks = Steps = Unpainted = 0;
    GetWindowRect(MovedWindow, &Rect);
    SetCursorPos(Rect.left + 60, Rect.top + 10);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    SetTimer(MovedWindow, 1, 5000, NULL);
    Start = GetTickCount();
    SendMessageW(MovedWindow, WM_SYSCOMMAND, SC_MOVE + HTCAPTION, 0);
    Start = GetTickCount() - Start;
    KillTimer(MovedWindow, 1);
    PaintTime = 0;
    PaintAsks = FALSE;
    trace("Paint time %lu: %ld steps in %lu ms, %ld paints, %ld unpainted, %ld asks\n", Time, Steps, Start, Paints,
          Unpainted, Asks);
    return Start;
}

START_TEST(MoveExposedPaint)
{
    WNDCLASSW Class = { 0 };
    BOOL DragFull = FALSE;
    HANDLE Thread;
    DWORD Time;

    SystemParametersInfoW(SPI_GETDRAGFULLWINDOWS, 0, &DragFull, 0);
    if (!DragFull)
        SystemParametersInfoW(SPI_SETDRAGFULLWINDOWS, TRUE, NULL, 0);

    Class.lpfnWndProc = PaintProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = PAINT_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Class.lpfnWndProc = MoveProc;
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpszClassName = MOVE_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, PaintThread, NULL, 0, NULL);
    WaitForSingleObject(Ready, INFINITE);
    MovedWindow = CreateWindowExW(WS_EX_TOPMOST, MOVE_CLASS, L"Mover", WS_CAPTION | WS_POPUP | WS_VISIBLE, 80, 80, 240,
                                       160, NULL, NULL, NULL, NULL);
    ok(PaintWindow != NULL && MovedWindow != NULL, "No windows\n");

    /* Each step waits for the paint of the window behind */
    MoveOverPainter(5, FALSE);
    ok(Steps == MOVE_STEPS, "Got %ld steps\n", Steps);
    ok(Unpainted == 0, "%ld of %ld steps began before the window behind was painted\n", Unpainted, Steps);

    /* As does a painter that takes as long as a file list on a slow processor */
    MoveOverPainter(100, FALSE);
    ok(Steps == MOVE_STEPS, "Got %ld steps\n", Steps);
    ok(Unpainted == 0, "%ld of %ld steps began before the window behind was painted\n", Unpainted, Steps);

    /* A painter that needs the moving thread does not hold the move up */
    Time = MoveOverPainter(1, TRUE);
    ok(Steps == MOVE_STEPS, "Got %ld steps\n", Steps);
    ok(Unpainted == 0, "%ld of %ld steps began before the window behind was painted\n", Unpainted, Steps);
    ok(Time < MOVE_STEPS * 50, "The move took %lu ms\n", Time);

    /* The move goes on without a painter that takes too long */
    Time = MoveOverPainter(400, FALSE);
    ok(Steps == MOVE_STEPS, "Got %ld steps\n", Steps);
    ok(Time < MOVE_STEPS * 150, "The move took %lu ms\n", Time);

    DestroyWindow(MovedWindow);
    PostMessageW(PaintWindow, WM_CLOSE, 0, 0);
    WaitForSingleObject(Thread, 5000);
    CloseHandle(Thread);
    CloseHandle(Ready);
    if (!DragFull)
        SystemParametersInfoW(SPI_SETDRAGFULLWINDOWS, FALSE, NULL, 0);
    UnregisterClassW(PAINT_CLASS, GetModuleHandleW(NULL));
    UnregisterClassW(MOVE_CLASS, GetModuleHandleW(NULL));
}
