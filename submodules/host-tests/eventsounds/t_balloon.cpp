/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A notification of the taskbar plays the notification sound when it is shown, unless its program asks for none
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eventsounds.h"

typedef struct { int left, top, right, bottom; } RECT;
typedef struct { int x, y; } POINT;
typedef struct { BYTE fsState; } TBBUTTON;
#define NIIF_ICON_MASK 0xF
#define NIIF_NOSOUND 0x10
#define NIN_BALLOONSHOW 0x402
#define NIN_BALLOONTIMEOUT 0x404
#define TBSTATE_HIDDEN 8
#define TNWM_GETICONANCHOR 1
#define BALLOON_MAXWIDTH 340

struct InternalIconData
{
    HWND hWnd;
    HICON hIcon;
    UINT uID, Kind;
    DWORD dwInfoFlags;
    WCHAR szTip[8], szInfo[8], szInfoTitle[8];
};

static bool Hidden, Plasma;

struct CNotifyToolbar
{
    HWND m_hWnd;
    bool IsModern() { return false; }
    bool GetButton(int, TBBUTTON *) { return false; }
    bool GetItemRect(int, RECT *) { return false; }
    void ClientToScreen(RECT *) { }
    void SendNotifyCallback(InternalIconData *, UINT) { }
};

struct CTooltips
{
    void SetTitle(PCWSTR, WPARAM) { }
    void TrackPosition(int, int) { }
    void SetMaxTipWidth(int) { }
    void UpdateTipText(HWND, LPARAM, PCWSTR) { }
    void TrackActivate(HWND, LPARAM) { }
};

class CBalloonQueue
{
public:
    static const int MinTimeout = 10000, MaxTimeout = 30000;
    struct Info
    {
        InternalIconData *pSource;
        WCHAR szInfo[8], szInfoTitle[8];
        WPARAM uIcon;
        UINT uTimeout;
    };
    HWND m_hwndParent;
    CTooltips *m_tooltips;
    CNotifyToolbar *m_toolbar;
    InternalIconData *m_current;

    int IndexOf(InternalIconData *) { return -1; }
    void SetTimer(int) { }
    void BalloonApp(InternalIconData *, PWSTR App, int) { App[0] = 0; }
    static VOID ToastClosed(PVOID, PVOID, UINT) { }
    void Close(InternalIconData *, UINT) { }
    bool ShowPlasma(InternalIconData *notifyItem);
    void Show(Info &info);
};

static HWND GetParent(HWND Window) { return NULL; }
static intptr_t SendMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam) { return 0; }
static bool TrayGetIconOwnerPath(HWND Window, PWSTR Path, UINT Size) { return false; }
static bool GetVersionInfoString(PCWSTR Path, PCWSTR Name, PWSTR Text, UINT Size) { return false; }
static PCWSTR PathFindFileNameW(PCWSTR Path) { return Path; }
static void PathRemoveExtensionW(PWSTR Path) { }
static void StringCchCopyW(PWSTR Target, size_t Size, PCWSTR Source) { wcsncpy(Target, Source, Size); }
static void TrayNotifications_Add(HWND, UINT, PCWSTR, PCWSTR, PCWSTR, HICON) { }
static bool TrayNotifications_IsHidden() { return Hidden; }
static bool PlasmaToast_Available() { return true; }
static void PlasmaToast_Close(PVOID Key) { }
template<class... T> static bool PlasmaToast_Show(T...) { return Plasma; }

#include "balloon.inc"

int main()
{
    CNotifyToolbar Toolbar = {};
    CTooltips Tooltips;
    CBalloonQueue Queue = {};
    InternalIconData Item = {};
    CBalloonQueue::Info Info = { &Item };

    Queue.m_toolbar = &Toolbar;
    Queue.m_tooltips = &Tooltips;

    Queue.ShowPlasma(&Item);
    Expect("card that could not be shown", L"");
    Plasma = true;
    Queue.ShowPlasma(&Item);
    Expect("card", L"SystemNotification");
    Queue.Show(Info);
    Expect("balloon", L"SystemNotification");

    Item.dwInfoFlags = NIIF_NOSOUND | 1;
    Queue.ShowPlasma(&Item);
    Expect("card without sound", L"");
    Queue.Show(Info);
    Expect("balloon without sound", L"");

    Item.dwInfoFlags = 0;
    Hidden = true;
    Queue.ShowPlasma(&Item);
    Expect("card while notifications are hidden", L"");
    Queue.Show(Info);
    Expect("balloon while notifications are hidden", L"");
    return HOST_CHECK_DONE();
}
