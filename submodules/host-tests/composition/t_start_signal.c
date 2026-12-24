/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only a display change makes the compositor look for a Direct3D output again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/system/dwm/main.c"
typedef struct _IRP *PIRP;
typedef struct _KDPC *PRKDPC;
typedef struct _KTIMER *PKTIMER;
#include <hostrt.h>

static int Signals, Reloads;

static void CDECL SignalStart(void) { ++Signals; }
static void WINAPI ReloadWidgets(void) { ++Reloads; }

HMODULE WINAPI
GetModuleHandleW(LPCWSTR Name)
{
    return (HMODULE)(ULONG_PTR)(Name[0] == L'u' ? 2 : 1);
}

FARPROC WINAPI
GetProcAddress(HMODULE Module, LPCSTR Name)
{
    if (Module == (HMODULE)2)
        return (FARPROC)ReloadWidgets;
    HOST_CHECK(Name == (LPCSTR)(ULONG_PTR)1001);
    return (FARPROC)SignalStart;
}

LONG_PTR WINAPI
GetWindowLongPtrW(HWND Window, int Index)
{
    return 0;
}

static void
Send(UINT Message, int ExpectedSignals)
{
    Signals = 0;
    HOST_CHECK(DwmNotificationWindowProc((HWND)1, Message, 0, 0) == 0);
    HOST_CHECK_MSG(Signals == ExpectedSignals, "message %#x gave %d signals", Message, Signals);
}

int
main(void)
{
    Send(WM_DISPLAYCHANGE, 1);
    Send(WM_SETTINGCHANGE, 0);
    Send(WM_SYSCOLORCHANGE, 0);
    Send(WM_DWMCOMPOSITIONCHANGED, 0);
    Send(WM_THEMECHANGED, 0);
    HOST_CHECK(Reloads == 1);
    return HOST_CHECK_DONE();
}
