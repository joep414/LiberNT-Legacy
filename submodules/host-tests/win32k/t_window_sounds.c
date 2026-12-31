/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A visible top-level window that changes state, opens or closes asks for the sound of that event
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/winpos.c"
#include <hostrt.h>

#define NO_SOUND 0xFFFFFFFFu

static DESKTOP Default;
static DESKTOPINFO DesktopInfo;
static MONITOR Monitor;
SPIVALUES gspv;
static WINSTATION_OBJECT InputStation;
static THREADINFO Thread;
static USER_MESSAGE_QUEUE Queue;
static WND Desktop;
static ULONG Sound, Sounds;

VOID FASTCALL IntPlayEventSound(ULONG Event)
{
    Sound = Event;
    Sounds++;
}

PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return &Thread; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
VOID FASTCALL UserReferenceObject(PVOID Object) {}
BOOL FASTCALL UserDereferenceObject(PVOID Object) { return FALSE; }
PWINSTATION_OBJECT UserGetDisplayInputWindowStation(VOID) { return &InputStation; }
BOOL IntCompositionOwnsWindow(PWND Window) { return FALSE; }
BOOL IntIsTrayWindow(PWND Window) { return Window->spwndParent == &Desktop && !(Window->ExStyle & WS_EX_TOOLWINDOW); }
LRESULT APIENTRY co_HOOK_CallHooks(INT HookId, INT Code, WPARAM wParam, LPARAM lParam) { return 0; }
LRESULT FASTCALL co_IntSendMessageNoWait(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) { return TRUE; }
BOOL FASTCALL co_UserRedrawWindow(PWND Window, const RECTL *Rect, PREGION Region, ULONG Flags) { return TRUE; }
PMONITOR NTAPI UserMonitorFromRect(PRECTL Rect, DWORD Flags) { return &Monitor; }
PMONITOR NTAPI UserGetPrimaryMonitor(VOID) { return &Monitor; }
BOOL FASTCALL UserGetDepartedRect(PWND Window, PRECTL Rect) { return FALSE; }
UINT FASTCALL IntGetWindowSnapEdge(PWND Wnd) { return HTNOWHERE; }
VOID FASTCALL IntSetSnapEdge(PWND Wnd, UINT Edge) {}
VOID FASTCALL IntRememberSnapQuarter(PWND Wnd) {}
VOID FASTCALL IntRememberSnapPlace(PWND Wnd) {}
VOID FASTCALL IntForgetSnapPlace(PWND Wnd) {}
BOOL FASTCALL IntShowOwnedPopups(PWND Owner, BOOL Show) { return TRUE; }
LONG NTAPI UserGetWindowViewMetric(PWND Window, ULONG Index) { return 1; }
LONG NTAPI UserWindowViewToPhysical(PWND Window, LONG Value) { return Value; }
LONG NTAPI UserGetWindowSystemMetrics(PWND Window, ULONG Index) { return 100; }
LRESULT FASTCALL co_IntSendSystemMessage(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) { return 0; }

ULONG FASTCALL IntSetStyle(PWND Wnd, ULONG Set, ULONG Clear)
{
    ULONG Old = Wnd->style;

    Wnd->style = (Old | Set) & ~Clear;
    return Old;
}

LONG FASTCALL UserGetSystemMetrics(ULONG Index) { return 100; }
VOID co_IntShellHookNotify(WPARAM Message, WPARAM wParam, LPARAM lParam) {}
VOID UserReleaseBootDisplay(VOID) {}
VOID FASTCALL co_IntUpdateFullscreenState(PWND Window) {}
VOID IntCompositionQueryMinimizeRect(PWND Wnd) {}
VOID IntCompositionOnWindowHide(PWND Wnd) {}
VOID IntCompositionOnWindowResize(PWND Wnd) {}
PSURFACE IntCompositionGetRedirectSurface(PWND Wnd) { return NULL; }
VOID IntLayeredChangeBegin(PWND pWnd) {}
VOID IntLayeredChangeEnd(PWND pWnd) {}
VOID IntLayeredStepAside(VOID) {}
VOID IntSaveBitsOnWindowChange(PWND Window) {}
VOID IntSaveBitsOnShow(PWND Window) {}
VOID IntSaveBitsOnHide(PWND Window, PREGION ExposedRgn) {}
VOID IntSaveBitsDiscard(PWND Window) {}
VOID co_IntSizeStepShow(PWND Window) {}
HDC IntSizeStepHold(PWND Window) { return NULL; }
BOOL IntSizeStepKeepExposed(PWND Window, PREGION ExposedRgn) { return FALSE; }
VOID DceResetActiveDCEs(PWND Window) {}
VOID IntNotifyWinEvent(DWORD Event, PWND pWnd, LONG idObject, LONG idChild, DWORD flags) {}
VOID IntUpdatePaintCountVisibility(PWND Window, BOOL Visible) {}

static VOID Init(PWND Window, DWORD Style, PWND Parent)
{
    RtlZeroMemory(Window, sizeof(*Window));
    Window->style = Style;
    Window->spwndParent = Parent;
    Window->head.rpdesk = &Default;
    Window->head.pti = &Thread;
    Window->head.h = (HANDLE)Window;
    Window->head.cLockObj = 1;
    Window->InternalPosInitialized = TRUE;
    Sound = NO_SOUND;
    Sounds = 0;
}

static VOID CheckState(const char *What, DWORD Style, UINT InternalFlags, PWND Parent, UINT Command, ULONG Expected)
{
    static WND Window;
    USER_REFERENCE_ENTRY Ref;
    RECTL Position;

    Init(&Window, Style, Parent);
    Window.InternalPos.flags = InternalFlags;
    UserRefObjectCo(&Window, &Ref);
    co_WinPosMinMaximize(&Window, Command, &Position);
    UserDerefObjectCo(&Window);
    HOST_CHECK_MSG(Sound == Expected && Sounds == (Expected != NO_SOUND), "%s: asked %u times, last for sound %d",
                   What, (unsigned)Sounds, (int)Sound);
}

static VOID CheckShown(const char *What, DWORD ExStyle, UINT Flags, ULONG Expected)
{
    static WND Window;
    WINPOS_ENTRY Entry;

    Init(&Window, WS_OVERLAPPEDWINDOW | ((Flags & SWP_HIDEWINDOW) ? WS_VISIBLE : 0), &Desktop);
    Window.ExStyle = ExStyle;
    RtlZeroMemory(&Entry, sizeof(Entry));
    Entry.Window = &Window;
    Entry.WinPos.hwnd = (HWND)&Window;
    Entry.WinPos.flags = Flags | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW;
    Entry.Flags = Entry.WinPos.flags;
    co_WinPosBatchApply(&Entry, TRUE);
    HOST_CHECK_MSG(Sound == Expected && Sounds == (Expected != NO_SOUND), "%s: asked %u times, last for sound %d",
                   What, (unsigned)Sounds, (int)Sound);
}

int main(void)
{
    const DWORD Normal = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
    static WND Frame;

    Thread.MessageQueue = &Queue;
    gspv.mm.iArrange = ARW_HIDE;
    Default.rpwinstaParent = &InputStation;
    Default.pDeskInfo = &DesktopInfo;
    DesktopInfo.spwnd = &Desktop;
    Init(&Desktop, WS_VISIBLE, NULL);
    Desktop.fnid = FNID_DESKTOP;
    Init(&Frame, Normal, &Desktop);

    CheckState("minimize", Normal, 0, &Desktop, SW_MINIMIZE, EVENT_SOUND_MINIMIZE);
    CheckState("minimize a maximized window", Normal | WS_MAXIMIZE, 0, &Desktop, SW_SHOWMINIMIZED, EVENT_SOUND_MINIMIZE);
    CheckState("maximize", Normal, 0, &Desktop, SW_MAXIMIZE, EVENT_SOUND_MAXIMIZE);
    CheckState("restore a minimized window", Normal | WS_MINIMIZE, 0, &Desktop, SW_RESTORE, EVENT_SOUND_RESTOREUP);
    CheckState("restore a minimized window to maximized", Normal | WS_MINIMIZE, WPF_RESTORETOMAXIMIZED, &Desktop,
               SW_RESTORE, EVENT_SOUND_RESTOREUP);
    CheckState("restore a maximized window", Normal | WS_MAXIMIZE, 0, &Desktop, SW_RESTORE, EVENT_SOUND_RESTOREDOWN);
    CheckState("minimize again", Normal | WS_MINIMIZE, 0, &Desktop, SW_MINIMIZE, NO_SOUND);
    CheckState("restore a normal window", Normal, 0, &Desktop, SW_RESTORE, NO_SOUND);
    CheckState("maximize a hidden window", WS_OVERLAPPEDWINDOW, 0, &Desktop, SW_MAXIMIZE, NO_SOUND);
    CheckState("maximize a window inside another", WS_CHILD | Normal, 0, &Frame, SW_MAXIMIZE, NO_SOUND);

    CheckShown("open a window", 0, SWP_SHOWWINDOW, EVENT_SOUND_OPEN);
    CheckShown("close a window", 0, SWP_HIDEWINDOW, EVENT_SOUND_CLOSE);
    CheckShown("show a tool window", WS_EX_TOOLWINDOW, SWP_SHOWWINDOW, NO_SOUND);
    CheckShown("hide a tool window", WS_EX_TOOLWINDOW, SWP_HIDEWINDOW, NO_SOUND);
    return HOST_CHECK_DONE();
}
