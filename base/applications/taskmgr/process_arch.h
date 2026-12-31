/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Name of the architecture a process runs, and its 16-bit program
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline const WCHAR* TmMachineName(USHORT machine)
{
    switch (machine)
    {
    case IMAGE_FILE_MACHINE_I386:    return L"x86";
    case IMAGE_FILE_MACHINE_AMD64:
    case IMAGE_FILE_MACHINE_ARM64EC: return L"x64";
    case IMAGE_FILE_MACHINE_ARM64:   return L"ARM64";
    case IMAGE_FILE_MACHINE_RISCV64: return L"RISCV64";
    default:                         return L"";
    }
}

/* ntvdm.exe -a "program" arguments: finds the 16-bit program that this process runs */
static inline BOOL TmWin16Program(const WCHAR* image, const WCHAR* commandLine, WCHAR* program, int cch)
{
    const WCHAR* name = wcsrchr(image, L'\\');
    const WCHAR* start = wcsstr(commandLine, L"\" -a \"");
    const WCHAR* end;

    if (!name || lstrcmpiW(name + 1, L"ntvdm.exe") || !start) return FALSE;
    start += 6;
    end = wcschr(start, L'"');
    if (!end || end == start || end - start >= cch) return FALSE;
    lstrcpynW(program, start, (int)(end - start) + 1);
    return TRUE;
}
