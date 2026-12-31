/*
 * PROJECT:     LiberNT Virtual DOS Machine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs one 16-bit Windows program
 * COPYRIGHT:   Copyright 2026 The LiberNT Project
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winreg.h>
#include <winuser.h>
#include <wchar.h>
#include <string.h>

#include "resource.h"

#define APPCOMPAT_POLICY_KEY    L"Software\\Policies\\Microsoft\\Windows\\AppCompat"
#define WOW_KEY                 L"System\\CurrentControlSet\\Control\\WOW"

/* Longest command tail that fits in a program segment prefix */
#define MAX_COMMAND_TAIL        126

#pragma pack(push, 1)
typedef struct _LOADPARAMS16
{
    WORD Environment;
    DWORD CommandLine;
    DWORD ShowCommand;
    DWORD Reserved;
} LOADPARAMS16;
#pragma pack(pop)

typedef WORD (WINAPI *PLOAD_LIBRARY16)(LPCSTR);
typedef WORD (WINAPI *PLOAD_MODULE16)(LPCSTR, LPVOID);
typedef VOID (WINAPI *PRESTORE_THUNK_LOCK)(DWORD);
typedef VOID (WINAPI *PRELEASE_THUNK_LOCK)(DWORD*);
typedef DWORD (WINAPI *PMAP_LS)(LPCVOID);

static int
ShowMessage(UINT Id, PCWSTR Program, UINT Type)
{
    WCHAR Title[128], Format[512], Text[512 + MAX_PATH];

    LoadStringW(GetModuleHandleW(NULL), IDS_TITLE, Title, ARRAYSIZE(Title));
    LoadStringW(GetModuleHandleW(NULL), Id, Format, ARRAYSIZE(Format));
    _snwprintf(Text, ARRAYSIZE(Text), Format, Program);
    Text[ARRAYSIZE(Text) - 1] = UNICODE_NULL;
    return MessageBoxW(NULL, Text, Title, Type | MB_SETFOREGROUND);
}

/* 16-bit programs run only after an administrator has turned them on */
static BOOL
IsAllowed(PCWSTR Program)
{
    DWORD Value, Size = sizeof(Value);
    LONG Error;
    HKEY Key;

    if (RegGetValueW(HKEY_LOCAL_MACHINE, APPCOMPAT_POLICY_KEY, L"VDMDisallowed", RRF_RT_REG_DWORD, NULL, &Value, &Size) == ERROR_SUCCESS)
    {
        if (Value) ShowMessage(IDS_DISALLOWED, Program, MB_ICONSTOP);
        return !Value;
    }

    Size = sizeof(Value);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, WOW_KEY, L"DisallowedPolicyDefault", RRF_RT_REG_DWORD, NULL, &Value, &Size) == ERROR_SUCCESS)
    {
        if (Value) ShowMessage(IDS_DISALLOWED, Program, MB_ICONSTOP);
        return !Value;
    }

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, WOW_KEY, 0, KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
    {
        ShowMessage(IDS_NOT_ADMIN, Program, MB_ICONINFORMATION);
        return FALSE;
    }

    if (ShowMessage(IDS_ENABLE, Program, MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES)
    {
        RegCloseKey(Key);
        return FALSE;
    }

    Value = 0;
    Error = RegSetValueExW(Key, L"DisallowedPolicyDefault", 0, REG_DWORD, (PBYTE)&Value, sizeof(Value));
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS;
}

/* 16-bit programs understand only 8.3 names */
static VOID
ShortenEnvironment(VOID)
{
    PWSTR Strings = GetEnvironmentStringsW(), Entry, Value;
    WCHAR Name[64], Path[MAX_PATH];
    DWORD Length;

    if (!Strings) return;
    for (Entry = Strings; *Entry; Entry += wcslen(Entry) + 1)
    {
        Value = wcschr(Entry + 1, L'=');
        if (Entry[0] == L'=' || !Value || Value - Entry >= ARRAYSIZE(Name)) continue;
        if (!Value[1] || Value[2] != L':' || Value[3] != L'\\' || wcschr(Value, L';')) continue;

        Length = GetShortPathNameW(Value + 1, Path, ARRAYSIZE(Path));
        if (!Length || Length >= ARRAYSIZE(Path)) continue;
        wcsncpy(Name, Entry, Value - Entry);
        Name[Value - Entry] = UNICODE_NULL;
        SetEnvironmentVariableW(Name, Path);
    }
    FreeEnvironmentStringsW(Strings);
}

/* Splits "ntvdm.exe" -a "program" arguments, and returns the arguments as they were typed */
static PCWSTR
ParseCommandLine(PWSTR Program, SIZE_T Count)
{
    PCWSTR Next = GetCommandLineW(), End;
    BOOL Quoted = FALSE;

    for (; *Next && (Quoted || *Next != L' '); Next++)
        if (*Next == L'\"') Quoted = !Quoted;
    while (*Next == L' ') Next++;

    if (wcsncmp(Next, L"-a \"", 4)) return NULL;
    Next += 4;
    End = wcschr(Next, L'\"');
    if (!End || End == Next || (SIZE_T)(End - Next) >= Count) return NULL;

    wcsncpy(Program, Next, End - Next);
    Program[End - Next] = UNICODE_NULL;
    for (Next = End + 1; *Next == L' '; Next++);
    return Next;
}

int WINAPI
wWinMain(HINSTANCE Instance, HINSTANCE Previous, PWSTR Unused, int Show)
{
    static CHAR CommandLine[MAX_COMMAND_TAIL + 2];
    static WORD ShowCommand[2];
    static LOADPARAMS16 Parameters;
    WCHAR Program[MAX_PATH], Path[MAX_PATH];
    CHAR ProgramA[MAX_PATH];
    PLOAD_LIBRARY16 LoadLibrary16;
    PLOAD_MODULE16 LoadModule16;
    PRESTORE_THUNK_LOCK RestoreThunkLock;
    PRELEASE_THUNK_LOCK ReleaseThunkLock;
    PMAP_LS MapLS;
    PCWSTR Arguments;
    HMODULE Kernel;
    DWORD Length, Count;
    WORD Module;
    UINT Id;

    Arguments = ParseCommandLine(Program, ARRAYSIZE(Program));
    if (!Arguments) return ERROR_INVALID_PARAMETER;
    if (!IsAllowed(Program)) return ERROR_VDM_DISALLOWED;

    ShortenEnvironment();
    Length = GetCurrentDirectoryW(ARRAYSIZE(Path), Path);
    if (Length && Length < ARRAYSIZE(Path))
    {
        Length = GetShortPathNameW(Path, Path, ARRAYSIZE(Path));
        if (Length && Length < ARRAYSIZE(Path)) SetCurrentDirectoryW(Path);
    }

    Length = GetShortPathNameW(Program, Path, ARRAYSIZE(Path));
    if (!Length || Length >= ARRAYSIZE(Path)) wcscpy(Path, Program);
    WideCharToMultiByte(CP_ACP, 0, Path, -1, ProgramA, sizeof(ProgramA), NULL, NULL);

    Kernel = LoadLibraryW(L"krnl386.exe16");
    if (!Kernel)
    {
        ShowMessage(IDS_START_FAILED, Program, MB_ICONSTOP);
        return ERROR_MOD_NOT_FOUND;
    }
    LoadLibrary16 = (PVOID)GetProcAddress(Kernel, "LoadLibrary16");
    LoadModule16 = (PVOID)GetProcAddress(Kernel, "LoadModule16");
    RestoreThunkLock = (PVOID)GetProcAddress(Kernel, "RestoreThunkLock");
    ReleaseThunkLock = (PVOID)GetProcAddress(Kernel, "ReleaseThunkLock");
    MapLS = (PVOID)GetProcAddress(Kernel, "MapLS");

    for (Length = wcslen(Arguments); Length; Length--)
    {
        Count = WideCharToMultiByte(CP_ACP, 0, Arguments, Length, CommandLine + 1, MAX_COMMAND_TAIL, NULL, NULL);
        if (Count) break;
    }
    CommandLine[0] = Length ? (CHAR)Count : 0;

    ShowCommand[0] = 2;
    ShowCommand[1] = (WORD)Show;
    Parameters.CommandLine = MapLS(CommandLine);
    Parameters.ShowCommand = MapLS(ShowCommand);

    RestoreThunkLock(1);

    /* Some programs expect these to be there without loading them */
    LoadLibrary16("gdi.exe");
    LoadLibrary16("user.exe");
    LoadLibrary16("mmsystem.dll");

    Module = LoadModule16(ProgramA, &Parameters);
    ReleaseThunkLock(&Count);
    if (Module < 32)
    {
        switch (Module)
        {
            case 0:
            case 8:
                Id = IDS_NO_MEMORY;
                break;
            case 2:
            case 3:
                Id = IDS_MISSING_DLL;
                break;
            case 11:
                Id = IDS_BAD_PROGRAM;
                break;
            default:
                Id = IDS_START_FAILED;
                break;
        }
        ShowMessage(Id, Program, MB_ICONSTOP);
        ExitProcess(Module);
    }

    /* The process ends with its last 16-bit task */
    Sleep(INFINITE);
    return 0;
}
