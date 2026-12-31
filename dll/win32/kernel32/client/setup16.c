/*
 * PROJECT:     LiberNT system libraries
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Find the 32-bit program that runs in place of a 16-bit installer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <winver.h>
#include "include/process.h"

#define NDEBUG
#include <debug.h>

#define SETUP16_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\NtVdm64"

typedef struct _SETUP16_VERSION
{
    WCHAR InternalName[128];
    WCHAR ProductName[128];
    WCHAR ProductVersion[128];
} SETUP16_VERSION, *PSETUP16_VERSION;

static VOID
BasepQuerySetup16String(PVOID Version, PCWSTR Language, PCWSTR Name, PWSTR Value, SIZE_T Count)
{
    WCHAR Block[64];
    PWSTR Text;
    UINT Length;

    Value[0] = UNICODE_NULL;
    _snwprintf(Block, ARRAYSIZE(Block), L"\\StringFileInfo\\%ls\\%ls", Language, Name);
    if (VerQueryValueW(Version, Block, (PVOID*)&Text, &Length) && Length)
    {
        wcsncpy(Value, Text, min(Length, Count - 1));
        Value[min(Length, Count - 1)] = UNICODE_NULL;
    }
}

static BOOL
BasepQuerySetup16Version(PCWSTR Module, PSETUP16_VERSION Result)
{
    WCHAR Language[9] = L"040904E4";
    PWORD Translation;
    PVOID Version;
    DWORD Size;
    UINT Length;
    BOOL Success;

    Size = GetFileVersionInfoSizeW(Module, NULL);
    if (!Size) return FALSE;
    Version = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (!Version) return FALSE;

    Success = GetFileVersionInfoW(Module, 0, Size, Version);
    if (Success)
    {
        if (VerQueryValueW(Version, L"\\VarFileInfo\\Translation", (PVOID*)&Translation, &Length) &&
            Length >= 2 * sizeof(WORD))
        {
            _snwprintf(Language, ARRAYSIZE(Language), L"%04X%04X", Translation[0], Translation[1]);
        }
        BasepQuerySetup16String(Version, Language, L"InternalName", Result->InternalName,
                                ARRAYSIZE(Result->InternalName));
        BasepQuerySetup16String(Version, Language, L"ProductName", Result->ProductName,
                                ARRAYSIZE(Result->ProductName));
        BasepQuerySetup16String(Version, Language, L"ProductVersion", Result->ProductVersion,
                                ARRAYSIZE(Result->ProductVersion));
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Version);
    return Success;
}

/* A pattern is the whole text, or the start of it followed by an asterisk */
static BOOL
BasepMatchSetup16Value(HKEY Key, PCWSTR Name, PCWSTR Text)
{
    WCHAR Pattern[128];
    DWORD Size = sizeof(Pattern);
    SIZE_T Length;

    if (RegGetValueW(Key, NULL, Name, RRF_RT_REG_SZ, NULL, Pattern, &Size) != ERROR_SUCCESS) return FALSE;
    Length = wcslen(Pattern);
    if (Length && Pattern[Length - 1] == L'*') return !_wcsnicmp(Pattern, Text, Length - 1);
    return !_wcsicmp(Pattern, Text);
}

/* Replaces %m with the path of the 16-bit program and %c with its arguments */
static PWSTR
BasepExpandSetup16CommandLine(PCWSTR Program, PCWSTR Format, PCWSTR Module, PCWSTR Arguments)
{
    SIZE_T Length = wcslen(Program) + 4;
    PWSTR CommandLine, To;
    PCWSTR From, Insert;

    for (From = Format; *From; From++)
    {
        if (From[0] == L'%' && (From[1] == L'm' || From[1] == L'c'))
            Length += wcslen(*++From == L'm' ? Module : Arguments);
        else
            Length++;
    }

    CommandLine = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!CommandLine) return NULL;

    To = CommandLine + _snwprintf(CommandLine, Length, L"\"%ls\" ", Program);
    for (From = Format; *From; From++)
    {
        if (From[0] == L'%' && (From[1] == L'm' || From[1] == L'c'))
        {
            Insert = *++From == L'm' ? Module : Arguments;
            wcscpy(To, Insert);
            To += wcslen(Insert);
        }
        else
        {
            *To++ = *From;
        }
    }
    *To = UNICODE_NULL;
    return CommandLine;
}

/*
 * Many installers for 32-bit Windows have a 16-bit launcher. The system has no 16-bit subsystem, and like
 * 64-bit Windows it runs a 32-bit launcher in place of the ones listed in the registry.
 * Returns the command line to run, from the process heap, or NULL if the program is not one of them.
 */
PWSTR
NTAPI
BaseGetSetup16Replacement(IN PCWSTR ApplicationName,
                          IN PCWSTR Arguments)
{
    WCHAR Module[MAX_PATH], Name[64], Program[MAX_PATH], Format[MAX_PATH];
    SETUP16_VERSION Version;
    PWSTR CommandLine = NULL;
    HKEY Key, Entry;
    DWORD Index, Size, ProgramSize;
    ULONG Length;

    Length = GetFullPathNameW(ApplicationName, ARRAYSIZE(Module), Module, NULL);
    if (!Length || Length >= ARRAYSIZE(Module)) return NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SETUP16_KEY, 0, KEY_READ | KEY_WOW64_64KEY, &Key) != ERROR_SUCCESS) return NULL;
    if (!BasepQuerySetup16Version(Module, &Version))
    {
        RegCloseKey(Key);
        return NULL;
    }

    for (Index = 0; !CommandLine; Index++)
    {
        Size = ARRAYSIZE(Name);
        if (RegEnumKeyExW(Key, Index, Name, &Size, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        if (RegOpenKeyExW(Key, Name, 0, KEY_READ | KEY_WOW64_64KEY, &Entry) != ERROR_SUCCESS) continue;

        ProgramSize = sizeof(Program);
        Size = sizeof(Format);
        if (BasepMatchSetup16Value(Entry, L"InternalName", Version.InternalName) &&
            BasepMatchSetup16Value(Entry, L"ProductName", Version.ProductName) &&
            BasepMatchSetup16Value(Entry, L"ProductVersion", Version.ProductVersion) &&
            RegGetValueW(Entry, NULL, L"MappedExeName", RRF_RT_REG_SZ, NULL, Program, &ProgramSize) == ERROR_SUCCESS &&
            RegGetValueW(Entry, NULL, L"CommandLine", RRF_RT_REG_SZ, NULL, Format, &Size) == ERROR_SUCCESS)
        {
            CommandLine = BasepExpandSetup16CommandLine(Program, Format, Module, Arguments);
        }
        RegCloseKey(Entry);
    }

    RegCloseKey(Key);
    return CommandLine;
}

/* EOF */
