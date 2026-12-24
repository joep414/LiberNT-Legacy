/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The desktop gets its display mode back after a full-screen program, with and without a saved mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>

static const PCWSTR ValueNames[] =
{
    L"DefaultSettings.BitsPerPel", L"DefaultSettings.XResolution", L"DefaultSettings.YResolution",
    L"DefaultSettings.VRefresh", L"DefaultSettings.Flags"
};

typedef struct _SAVED_SETTINGS
{
    HKEY Key;
    BOOL Present[ARRAYSIZE(ValueNames)];
    DWORD Value[ARRAYSIZE(ValueNames)];
} SAVED_SETTINGS;

static BOOL
GetMode(DWORD Index, DEVMODEW *Mode)
{
    ZeroMemory(Mode, sizeof(*Mode));
    Mode->dmSize = sizeof(*Mode);
    return EnumDisplaySettingsW(NULL, Index, Mode);
}

static BOOL
FindGameMode(const DEVMODEW *Desktop, DEVMODEW *Game)
{
    DEVMODEW Mode;
    DWORD Index, Score, Best = 0;

    for (Index = 0; GetMode(Index, &Mode); Index++)
    {
        Score = (Mode.dmPelsWidth != Desktop->dmPelsWidth || Mode.dmPelsHeight != Desktop->dmPelsHeight) +
                (Mode.dmBitsPerPel != Desktop->dmBitsPerPel) + (Mode.dmBitsPerPel == 8);
        if (Score > Best)
        {
            Best = Score;
            *Game = Mode;
            Game->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT;
        }
    }
    return Best != 0;
}

static HKEY
OpenSettingsKey(VOID)
{
    static const WCHAR Prefix[] = L"\\Registry\\Machine\\";
    DISPLAY_DEVICEW Device;
    HKEY Key = NULL;
    DWORD Index;

    for (Index = 0; ; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            return NULL;
        if (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
            break;
    }
    if (_wcsnicmp(Device.DeviceKey, Prefix, ARRAYSIZE(Prefix) - 1) ||
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, Device.DeviceKey + ARRAYSIZE(Prefix) - 1, 0,
                      KEY_QUERY_VALUE | KEY_SET_VALUE, &Key))
    {
        return NULL;
    }
    return Key;
}

static VOID
RemoveSettings(SAVED_SETTINGS *Saved, DWORD Count)
{
    DWORD Index, Size;

    for (Index = 0; Index < Count; Index++)
    {
        Size = sizeof(Saved->Value[Index]);
        Saved->Present[Index] = !RegQueryValueExW(Saved->Key, ValueNames[Index], NULL, NULL,
                                                  (PBYTE)&Saved->Value[Index], &Size);
        RegDeleteValueW(Saved->Key, ValueNames[Index]);
    }
}

static VOID
RestoreSettings(const SAVED_SETTINGS *Saved, DWORD Count)
{
    DWORD Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Saved->Present[Index])
            RegSetValueExW(Saved->Key, ValueNames[Index], 0, REG_DWORD, (const BYTE *)&Saved->Value[Index], sizeof(DWORD));
    }
}

static VOID
CheckMode(DWORD Index, const DEVMODEW *Expected, PCSTR What)
{
    DEVMODEW Mode;

    ok(GetMode(Index, &Mode), "%s: no mode\n", What);
    ok(Mode.dmPelsWidth == Expected->dmPelsWidth && Mode.dmPelsHeight == Expected->dmPelsHeight &&
       Mode.dmBitsPerPel == Expected->dmBitsPerPel, "%s: %lux%lux%lu, expected %lux%lux%lu\n", What,
       Mode.dmPelsWidth, Mode.dmPelsHeight, Mode.dmBitsPerPel,
       Expected->dmPelsWidth, Expected->dmPelsHeight, Expected->dmBitsPerPel);
}

static VOID
ReturnToDesktop(const DEVMODEW *Desktop)
{
    DEVMODEW Mode;

    if (GetMode(ENUM_CURRENT_SETTINGS, &Mode) &&
        (Mode.dmPelsWidth != Desktop->dmPelsWidth || Mode.dmPelsHeight != Desktop->dmPelsHeight ||
         Mode.dmBitsPerPel != Desktop->dmBitsPerPel))
    {
        Mode = *Desktop;
        Mode.dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT;
        ChangeDisplaySettingsW(&Mode, 0);
    }
}

static VOID
TestRestore(const DEVMODEW *Desktop, DEVMODEW *Game, PCSTR What)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD ExitCode = MAXDWORD;
    LONG Result;

    trace("%s\n", What);
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(Command, L"\"%s\" FullscreenModeRestore child", Path);
    ok(CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process),
       "CreateProcessW: %lu\n", GetLastError());
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    ok(ExitCode == 0, "The full-screen process did not reach its mode: %lu\n", ExitCode);
    CheckMode(ENUM_CURRENT_SETTINGS, Desktop, "after the full-screen process");
    ok(GetSystemMetrics(SM_CXSCREEN) == (int)Desktop->dmPelsWidth, "screen width %d\n", GetSystemMetrics(SM_CXSCREEN));
    ReturnToDesktop(Desktop);

    Result = ChangeDisplaySettingsW(Game, CDS_FULLSCREEN);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "ChangeDisplaySettingsW: %ld\n", Result);
    CheckMode(ENUM_CURRENT_SETTINGS, Game, "full screen");
    CheckMode(ENUM_REGISTRY_SETTINGS, Desktop, "saved mode during full screen");
    Result = ChangeDisplaySettingsW(NULL, 0);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "ChangeDisplaySettingsW(NULL): %ld\n", Result);
    CheckMode(ENUM_CURRENT_SETTINGS, Desktop, "after ChangeDisplaySettingsW(NULL)");
    ReturnToDesktop(Desktop);
}

START_TEST(FullscreenModeRestore)
{
    DEVMODEW Desktop, Game, Mode;
    SAVED_SETTINGS Saved;
    char **Arguments;
    int Count;

    ok(GetMode(ENUM_CURRENT_SETTINGS, &Desktop), "No current mode\n");
    if (!FindGameMode(&Desktop, &Game))
    {
        skip("The display has a single mode\n");
        return;
    }

    Count = winetest_get_mainargs(&Arguments);
    if (Count >= 3 && !strcmp(Arguments[2], "child"))
    {
        BOOL Reached = ChangeDisplaySettingsW(&Game, CDS_FULLSCREEN) == DISP_CHANGE_SUCCESSFUL &&
                       GetMode(ENUM_CURRENT_SETTINGS, &Mode) && Mode.dmPelsWidth == Game.dmPelsWidth &&
                       Mode.dmPelsHeight == Game.dmPelsHeight && Mode.dmBitsPerPel == Game.dmBitsPerPel;

        ExitProcess(Reached ? 0 : 1);
    }

    trace("%lux%lux%lu and %lux%lux%lu\n", Desktop.dmPelsWidth, Desktop.dmPelsHeight, Desktop.dmBitsPerPel,
          Game.dmPelsWidth, Game.dmPelsHeight, Game.dmBitsPerPel);
    TestRestore(&Desktop, &Game, "settings as found");

    Saved.Key = OpenSettingsKey();
    if (!Saved.Key)
    {
        skip("The saved settings of the display cannot be changed\n");
        return;
    }
    RemoveSettings(&Saved, 1);
    TestRestore(&Desktop, &Game, "no saved color depth");
    RestoreSettings(&Saved, 1);
    RemoveSettings(&Saved, ARRAYSIZE(ValueNames));
    TestRestore(&Desktop, &Game, "no saved mode");
    RestoreSettings(&Saved, ARRAYSIZE(ValueNames));
    RegCloseKey(Saved.Key);
}
