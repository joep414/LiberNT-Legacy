/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Winlogon plays one sound for the window and menu events that come together, and none over the startup sound
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The host C library has its own timeval */
#define timeval winlogon_timeval
#include "base/system/winlogon/sas.c"
#undef timeval

#define CHECK_MSG(e, ...) do { Checks++; if (!(e)) { Failures++; printf("line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define CHECK(e) CHECK_MSG(e, "check failed: %s", #e)
#define SAS_WINDOW ((HWND)0x5A5)
#define USER_TOKEN ((HANDLE)0x100)
#define WINMM ((HMODULE)0x200)

static unsigned Checks, Failures;
static WLSESSION TestSession;
PWLSESSION WLSession = &TestSession;
static BOOL Impersonating, NoDevice, Playing;
static UINT_PTR Timer;
static int Timers, Plays, Beeps, Tries;
static char Silent[64], Played[32];

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}
const char *wine_dbgstr_wn(const WCHAR *String, int Count) { return ""; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }
DWORD WINAPI GetLastError(VOID) { return 0; }
VOID WINAPI Sleep(DWORD Milliseconds) { }
BOOL WINAPI Beep(DWORD Frequency, DWORD Duration) { Beeps++; return TRUE; }
BOOL WINAPI ImpersonateLoggedOnUser(HANDLE Token) { CHECK(Token == USER_TOKEN); Impersonating = TRUE; return TRUE; }
BOOL WINAPI RevertToSelf(VOID) { Impersonating = FALSE; return TRUE; }
LONG_PTR WINAPI GetWindowLongPtrA(HWND Window, INT Index) { return (LONG_PTR)&TestSession; }
LRESULT WINAPI DefWindowProcA(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam) { return 0; }
SC_HANDLE WINAPI OpenSCManagerW(LPCWSTR Machine, LPCWSTR Database, DWORD Access) { return (SC_HANDLE)1; }
SC_HANDLE WINAPI OpenSCManagerA(LPCSTR Machine, LPCSTR Database, DWORD Access) { return (SC_HANDLE)1; }
SC_HANDLE WINAPI OpenServiceW(SC_HANDLE Manager, LPCWSTR Name, DWORD Access) { return (SC_HANDLE)2; }
BOOL WINAPI CloseServiceHandle(SC_HANDLE Handle) { return TRUE; }
HMODULE WINAPI LoadLibraryW(LPCWSTR Name) { return WINMM; }

BOOL WINAPI QueryServiceStatusEx(SC_HANDLE Service, SC_STATUS_TYPE Level, LPBYTE Buffer, DWORD Size, LPDWORD Needed)
{
    ((LPSERVICE_STATUS_PROCESS)Buffer)->dwCurrentState = SERVICE_RUNNING;
    return TRUE;
}

UINT_PTR WINAPI SetTimer(HWND Window, UINT_PTR Id, UINT Elapse, TIMERPROC Procedure)
{
    CHECK(Window == SAS_WINDOW && !Timer);
    Timer = Id;
    Timers++;
    return Id;
}

BOOL WINAPI KillTimer(HWND Window, UINT_PTR Id)
{
    CHECK(Id == Timer);
    Timer = 0;
    return TRUE;
}

static UINT WINAPI TestNumDevs(VOID) { return !NoDevice; }

static BOOL WINAPI TestPlaySound(LPCWSTR Name, HMODULE Module, DWORD Flags)
{
    char Text[32], Key[34];
    int i;

    for (i = 0; Name[i] && i < 31; i++)
        Text[i] = (char)Name[i];
    Text[i] = 0;
    Tries++;
    CHECK_MSG(Impersonating, "%s was not looked up for the user", Text);
    snprintf(Key, sizeof(Key), "|%s|", Text);
    if (strstr(Silent, Key) || (Playing && (Flags & SND_NOSTOP)))
        return FALSE;
    if (!strcmp(Text, "SystemStart"))
    {
        CHECK(!(Flags & SND_ASYNC));
        SASWindowProc(SAS_WINDOW, WM_LOGONNOTIFY, LN_PLAY_EVENT_SOUND, EVENT_SOUND_MINIMIZE);
        if (Timer)
            SASWindowProc(SAS_WINDOW, WM_TIMER, Timer, 0);
        CHECK_MSG(!Plays, "%s cut off the startup sound", Played);
        Impersonating = TRUE;
    }
    CHECK(Flags & SND_NODEFAULT);
    strcpy(Played, Text);
    Plays++;
    return TRUE;
}

FARPROC WINAPI GetProcAddress(HMODULE Module, LPCSTR Name)
{
    return !strcmp(Name, "PlaySoundW") ? (FARPROC)TestPlaySound : (FARPROC)TestNumDevs;
}

static VOID Begin(HANDLE Token)
{
    memset(&TestSession, 0, sizeof(TestSession));
    TestSession.SASWindow = SAS_WINDOW;
    TestSession.UserToken = Token;
    TestSession.LogonState = Token ? STATE_LOGGED_ON : STATE_LOGGED_OFF;
    Timer = 0;
    Timers = Plays = Beeps = Tries = 0;
    Played[0] = 0;
}

static VOID Notify(ULONG Event)
{
    SASWindowProc(SAS_WINDOW, WM_LOGONNOTIFY, LN_PLAY_EVENT_SOUND, Event);
}

static VOID Expect(const char *What, const char *Name)
{
    CHECK_MSG(!Plays, "%s: played before the events were collected", What);
    if (Timer)
        SASWindowProc(SAS_WINDOW, WM_TIMER, Timer, 0);
    CHECK_MSG(!strcmp(Played, Name) && Plays == !!Name[0], "%s: played %d sounds, last '%s'", What, Plays, Played);
    CHECK(!Timer && !Impersonating);
}

int main(void)
{
    static const char *const Names[EVENT_SOUND_COUNT] =
    {
        "Minimize", "Maximize", "RestoreUp", "RestoreDown", "Open", "Close", "MenuCommand", "MenuPopup"
    };
    PLOGON_SOUND_DATA Data;
    ULONG i;

    for (i = 0; i < EVENT_SOUND_COUNT; i++)
    {
        Begin(USER_TOKEN);
        Notify(i);
        Expect(Names[i], Names[i]);
    }

    Begin(USER_TOKEN);
    for (i = 0; i < 20; i++)
        Notify(EVENT_SOUND_MINIMIZE);
    CHECK(Timers == 1);
    Expect("all windows minimized", "Minimize");

    Begin(USER_TOKEN);
    Notify(EVENT_SOUND_MENUCOMMAND);
    Notify(EVENT_SOUND_MINIMIZE);
    Expect("minimized from a menu", "Minimize");

    strcpy(Silent, "|Close|Open|");
    Begin(USER_TOKEN);
    Notify(EVENT_SOUND_MENUCOMMAND);
    Notify(EVENT_SOUND_CLOSE);
    Expect("closed from a menu, no sound for closing", "MenuCommand");
    Begin(USER_TOKEN);
    Notify(EVENT_SOUND_OPEN);
    Expect("event without a sound", "");
    Silent[0] = 0;

    Begin(USER_TOKEN);
    Notify(EVENT_SOUND_COUNT);
    Notify(0x7FFFFFFF);
    Expect("unknown event", "");
    CHECK(!Tries);

    Begin(NULL);
    Notify(EVENT_SOUND_OPEN);
    Expect("nobody signed in", "");
    CHECK(!Tries);

    NoDevice = TRUE;
    Begin(USER_TOKEN);
    Notify(EVENT_SOUND_MINIMIZE);
    Expect("no sound device", "");
    CHECK_MSG(!Beeps, "a window event beeped");
    NoDevice = FALSE;

    Begin(USER_TOKEN);
    Data = calloc(1, sizeof(*Data));
    Data->UserToken = USER_TOKEN;
    Data->IsStartup = TRUE;
    PlayLogonSoundThread(Data);
    CHECK(Plays == 1 && !strcmp(Played, "SystemStart"));

    Begin(USER_TOKEN);
    SASWindowProc(SAS_WINDOW, WM_LOGONNOTIFY, LN_MESSAGE_BEEP, MB_ICONHAND);
    CHECK(Plays == 1 && !strcmp(Played, "SystemHand"));
    Playing = TRUE;
    Plays = 0;
    Notify(EVENT_SOUND_OPEN);
    SASWindowProc(SAS_WINDOW, WM_TIMER, Timer, 0);
    CHECK_MSG(!Plays, "the error box cut off its own sound with '%s'", Played);
    Playing = FALSE;
    Notify(EVENT_SOUND_CLOSE);
    Expect("after the message sound", "Close");
    Playing = TRUE;
    Plays = 0;
    Notify(EVENT_SOUND_MINIMIZE);
    Expect("while another window sound plays", "Minimize");
    Playing = FALSE;
    Begin(USER_TOKEN);
    Notify(EVENT_SOUND_MAXIMIZE);
    Expect("after the startup sound", "Maximize");
    printf("winlogon event sounds: %u checks, %u failures\n", Checks, Failures);
    return Failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
