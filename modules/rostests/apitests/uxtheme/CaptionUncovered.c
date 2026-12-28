/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a caption is complete when more of it becomes visible while it is painted
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>

#define WINDOW_WIDTH 500
#define WINDOW_HEIGHT 120
#define COVERED 200
#define MAX_CAPTION 64

typedef enum { UncoverNothing, UncoverByWindow, UncoverByMode } UNCOVER;

static DEVMODEW Desktop, Small;
static HWND Cover;
static UNCOVER Pending;
static BOOL KeepPlace;

static DWORD WINAPI
ModeThread(PVOID Mode)
{
    return ChangeDisplaySettingsW(Mode, Mode == &Desktop ? 0 : CDS_FULLSCREEN);
}

static VOID
SetMode(DEVMODEW *Mode)
{
    HANDLE Thread = CreateThread(NULL, 0, ModeThread, Mode, 0, NULL);
    DWORD Result = MAXDWORD;
    MSG Message;

    /* Another thread changes the mode, as another program does */
    while (MsgWaitForMultipleObjects(1, &Thread, FALSE, 15000, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1)
        PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE | PM_NOYIELD | PM_QS_SENDMESSAGE);
    GetExitCodeThread(Thread, &Result);
    CloseHandle(Thread);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%lux%lu: %ld\n", Mode->dmPelsWidth, Mode->dmPelsHeight, (LONG)Result);
}

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    UNCOVER Now = Pending;

    /* The theme asks for the icon while it paints the caption */
    if (Message == WM_GETICON && Now != UncoverNothing)
    {
        Pending = UncoverNothing;
        if (Now == UncoverByWindow)
            ShowWindow(Cover, SW_HIDE);
        else
            SetMode(&Desktop);
    }
    if (Message == WM_WINDOWPOSCHANGING && KeepPlace)
        ((WINDOWPOS *)lParam)->flags |= SWP_NOMOVE | SWP_NOSIZE;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID
Settle(DWORD Time)
{
    DWORD End = GetTickCount() + Time;
    LONG Left;
    MSG Message;

    while ((Left = (LONG)(End - GetTickCount())) > 0)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, Left, QS_ALLINPUT);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

static INT
CaptionHeight(VOID)
{
    return min(MAX_CAPTION, GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CYCAPTION));
}

static VOID
Capture(HWND Window, ULONG *Pixels)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), WINDOW_WIDTH, -MAX_CAPTION, 1, 32, BI_RGB } };
    PVOID Bits = NULL;
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    RECT Rect;

    GetWindowRect(Window, &Rect);
    ok(BitBlt(Memory, 0, 0, WINDOW_WIDTH, CaptionHeight(), Screen, Rect.left, Rect.top, SRCCOPY), "BitBlt failed\n");
    GdiFlush();
    CopyMemory(Pixels, Bits, WINDOW_WIDTH * MAX_CAPTION * sizeof(ULONG));
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static VOID
CheckCaption(HWND Window, const ULONG *Expected, const char *What)
{
    static ULONG Pixels[WINDOW_WIDTH * MAX_CAPTION];
    INT i, Different = 0, First = 0;

    Capture(Window, Pixels);
    for (i = 0; i < WINDOW_WIDTH * CaptionHeight(); i++)
    {
        if ((Pixels[i] ^ Expected[i]) & 0xF8F8F8)
        {
            if (!Different++)
                First = i;
        }
    }
    ok(Different == 0, "%s: %d caption pixels differ, first at %d,%d: %06lx, expected %06lx\n", What, Different,
       First % WINDOW_WIDTH, First / WINDOW_WIDTH, Pixels[First] & 0xFFFFFF, Expected[First] & 0xFFFFFF);
}

static VOID
PaintAndUncover(HWND Window, UNCOVER How, INT Paint)
{
    Pending = How;
    if (Paint == 0)
        SendMessageW(Window, WM_NCACTIVATE, TRUE, 0);
    else if (Paint == 1)
        RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    else if (Paint == 2)
        RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_ERASENOW);
    else
        SetWindowTextW(Window, L"Caption title");
    ok(Pending == UncoverNothing, "The caption was not painted\n");
    if (Pending == UncoverByMode)
        SetMode(&Desktop);
    Pending = UncoverNothing;
}

static BOOL
FindSmallMode(VOID)
{
    DWORD Index;

    Desktop.dmSize = sizeof(Desktop);
    if (!EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Desktop))
        return FALSE;
    Desktop.dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT;
    for (Index = 0; ; Index++)
    {
        ZeroMemory(&Small, sizeof(Small));
        Small.dmSize = sizeof(Small);
        if (!EnumDisplaySettingsW(NULL, Index, &Small))
            return FALSE;
        if (Small.dmPelsWidth >= 640 && Small.dmPelsWidth + COVERED <= Desktop.dmPelsWidth &&
            Small.dmPelsHeight <= Desktop.dmPelsHeight && Small.dmBitsPerPel == Desktop.dmBitsPerPel)
        {
            Small.dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT;
            return TRUE;
        }
    }
}

START_TEST(CaptionUncovered)
{
    static const char *const Paints[] = { "activation", "redraw", "erase", "new title" };
    static ULONG Expected[WINDOW_WIDTH * MAX_CAPTION];
    WNDCLASSW Class = { 0 };
    BOOL Composed = FALSE;
    char What[64];
    HWND Window;
    INT Paint, Left;

    if (!IsThemeActive() || (SUCCEEDED(DwmIsCompositionEnabled(&Composed)) && Composed))
    {
        skip("The caption is not drawn by the theme\n");
        return;
    }

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"CaptionUncovered";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW: %lu\n", GetLastError());

    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"Caption title", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             20, 20, WINDOW_WIDTH, WINDOW_HEIGHT, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW: %lu\n", GetLastError());
    SetForegroundWindow(Window);
    Settle(500);
    SendMessageW(Window, WM_NCACTIVATE, TRUE, 0);
    Capture(Window, Expected);
    Cover = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"Static", NULL, WS_POPUP,
                            20 + WINDOW_WIDTH - COVERED, 0, COVERED, WINDOW_HEIGHT, NULL, NULL, NULL, NULL);
    for (Paint = 0; Paint < (INT)ARRAYSIZE(Paints); Paint++)
    {
        SetWindowPos(Cover, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        Settle(100);
        PaintAndUncover(Window, UncoverByWindow, Paint);
        Settle(200);
        wsprintfA(What, "window gone during %s", Paints[Paint]);
        CheckCaption(Window, Expected, What);
        RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
    }
    DestroyWindow(Cover);

    if (FindSmallMode())
    {
        KeepPlace = FALSE;
        Left = Small.dmPelsWidth - WINDOW_WIDTH + COVERED;
        SetWindowPos(Window, HWND_TOPMOST, Left, 20, 0, 0, SWP_NOSIZE);
        KeepPlace = TRUE;
        for (Paint = 0; Paint < (INT)ARRAYSIZE(Paints); Paint++)
        {
            SetMode(&Small);
            Settle(300);
            PaintAndUncover(Window, UncoverByMode, Paint);
            Settle(700);
            wsprintfA(What, "larger desktop during %s", Paints[Paint]);
            CheckCaption(Window, Expected, What);
        }
        KeepPlace = FALSE;
    }
    else
    {
        skip("The display has no smaller mode\n");
    }
    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
