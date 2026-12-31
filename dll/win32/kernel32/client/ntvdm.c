/*
 * PROJECT:     LiberNT system libraries
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start 16-bit Windows programs in NTVDM
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "include/process.h"

#define NDEBUG
#include <debug.h>

#define APPCOMPAT_POLICY_KEY L"Software\\Policies\\Microsoft\\Windows\\AppCompat"

/*
 * Returns the command line that runs a 16-bit Windows program, from the process heap.
 * Returns NULL and sets the last error if this system cannot run it.
 */
PWSTR
NTAPI
BaseGetNtVdmCommandLine(IN PCWSTR ApplicationName,
                        IN PCWSTR Arguments,
                        IN DWORD MissingError)
{
    WCHAR Module[MAX_PATH], Program[MAX_PATH];
    DWORD Disallowed = 0, Size = sizeof(Disallowed);
    PWSTR CommandLine;
    ULONG Length;

    Length = GetSystemDirectoryW(Program, ARRAYSIZE(Program));
    if (!Length || Length + ARRAYSIZE(L"\\ntvdm.exe") > ARRAYSIZE(Program))
    {
        SetLastError(MissingError);
        return NULL;
    }
    wcscat(Program, L"\\ntvdm.exe");
    if (GetFileAttributesW(Program) == INVALID_FILE_ATTRIBUTES)
    {
        SetLastError(MissingError);
        return NULL;
    }

    RegGetValueW(HKEY_LOCAL_MACHINE, APPCOMPAT_POLICY_KEY, L"VDMDisallowed", RRF_RT_REG_DWORD, NULL, &Disallowed, &Size);
    if (Disallowed)
    {
        SetLastError(ERROR_VDM_DISALLOWED);
        return NULL;
    }

    Length = GetFullPathNameW(ApplicationName, ARRAYSIZE(Module), Module, NULL);
    if (!Length || Length >= ARRAYSIZE(Module))
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return NULL;
    }

    Length += wcslen(Program) + wcslen(Arguments) + ARRAYSIZE(L"\"\" -a \"\" ");
    CommandLine = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!CommandLine)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    _snwprintf(CommandLine, Length, L"\"%ls\" -a \"%ls\" %ls", Program, Module, Arguments);
    return CommandLine;
}

/* EOF */
