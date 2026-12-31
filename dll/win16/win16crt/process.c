/*
 * PROJECT:     LiberNT 16-bit support
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Windows 95 process flags for the 16-bit modules
 * COPYRIGHT:   Copyright 2026 The LiberNT Project
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>

#define PDB32_DEBUGGED      0x0001
#define PDB32_FILE_APIS_OEM 0x0040

DWORD WINAPI GetProcessFlags(DWORD processid)
{
    DWORD flags = 0;

    if (processid && processid != GetCurrentProcessId()) return 0;
    if (!AreFileApisANSI()) flags |= PDB32_FILE_APIS_OEM;
    if (IsDebuggerPresent()) flags |= PDB32_DEBUGGED;
    return flags;
}
