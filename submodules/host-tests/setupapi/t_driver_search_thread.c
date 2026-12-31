/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A search for drivers on removable media passes an empty drive over without asking for a disk
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <hostcheck.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winuser.h>

#define WM_SEARCH_FINISHED (WM_USER + 10)

typedef struct _DEVINSTDATA
{
    HWND hDialog;
    HANDLE hDevInfo;
    ULONG devInfoData;
    BOOL bUpdate;
} DEVINSTDATA, *PDEVINSTDATA;

static DWORD ErrorMode;
static BOOL Found;
static ULONG Searches, Finished, FailedInstalls;
static WPARAM Result;

static DWORD WINAPI TestGetThreadErrorMode(VOID) { return ErrorMode; }

static BOOL WINAPI TestSetThreadErrorMode(DWORD Mode, LPDWORD OldMode)
{
    if (OldMode)
        *OldMode = ErrorMode;
    ErrorMode = Mode;
    return TRUE;
}

static BOOL ScanFoldersForDriver(PDEVINSTDATA DevInstData)
{
    HOST_CHECK(ErrorMode & SEM_FAILCRITICALERRORS);
    HOST_CHECK(ErrorMode & SEM_NOGPFAULTERRORBOX);
    Searches++;
    return Found;
}

static BOOL NewDevSetFailedInstall(HANDLE DevInfo, PVOID Data, BOOL Set) { FailedInstalls += Set; return TRUE; }

static BOOL WINAPI TestPostMessage(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HOST_CHECK(Message == WM_SEARCH_FINISHED && !lParam);
    Result = wParam;
    Finished++;
    return TRUE;
}

#define GetThreadErrorMode TestGetThreadErrorMode
#define SetThreadErrorMode TestSetThreadErrorMode
#undef PostMessage
#define PostMessage TestPostMessage

#include "find_driver.h"

int main(void)
{
    DEVINSTDATA Data = { 0 };

    ErrorMode = SEM_NOGPFAULTERRORBOX;
    Found = TRUE;
    HOST_CHECK(FindDriverProc(&Data) == 0);
    HOST_CHECK(Searches == 1 && Finished == 1 && Result == 1 && FailedInstalls == 0);

    ErrorMode = SEM_NOGPFAULTERRORBOX;
    Found = FALSE;
    HOST_CHECK(FindDriverProc(&Data) == 0);
    HOST_CHECK(Searches == 2 && Finished == 2 && Result == 0 && FailedInstalls == 1);

    return HOST_CHECK_DONE();
}
