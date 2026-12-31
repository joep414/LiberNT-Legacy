/*
 * PROJECT:     LiberNT 16-bit support
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     16-bit task that lives as long as the 32-bit program that WinExec started
 * COPYRIGHT:   Copyright 2026 The LiberNT Project
 */

#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <wownt32.h>
#include <wine/winbase16.h>

#define START_TIMEOUT 10000

/* The command line is the process handle */
WORD WINAPI
WinMain16(HINSTANCE16 Instance, HINSTANCE16 Previous, LPSTR CommandLine, WORD Show)
{
    HANDLE Process = ULongToHandle(strtoul(CommandLine, NULL, 16));
    DWORD Count, ExitCode = 0;

    HeapFree(GetProcessHeap(), 0, CommandLine);

    /* The caller continues once the program is ready for input, so this keeps the Win16 lock */
    WaitForInputIdle(Process, START_TIMEOUT);

    ReleaseThunkLock(&Count);
    WaitForSingleObject(Process, INFINITE);
    RestoreThunkLock(Count);

    GetExitCodeProcess(Process, &ExitCode);
    CloseHandle(Process);
    ExitThread(ExitCode);
}
