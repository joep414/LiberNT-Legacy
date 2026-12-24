/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager asks for the size of a drive without a disk and no message box opens
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include "volume_size.h"

static WCHAR Root[] = L"A:\\";
static HWND Box;

static VOID CALLBACK
OnDialog(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[16];

    if (Object == OBJID_WINDOW && GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !lstrcmpW(Class, L"#32770"))
    {
        Box = Window;
        PostMessageW(Window, WM_CLOSE, 0, 0);
    }
}

static DWORD WINAPI
SizeThread(PVOID Parameter)
{
    ULONGLONG Total = 0;

    SetThreadErrorMode(0, NULL);
    SetLastError(ERROR_SUCCESS);
    if (TmVolumeSize(Root, &Total))
        return ERROR_SUCCESS;
    ok(GetThreadErrorMode() == 0, "the error mode is left at %#lx\n", GetThreadErrorMode());
    return ERROR_NOT_READY;
}

START_TEST(volume_size)
{
    HWINEVENTHOOK Hook;
    HANDLE Thread;
    DWORD Result;
    ULARGE_INTEGER Size;
    MSG Message;
    UINT Tested = 0;

    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, OnDialog, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "no window hook, error %lu\n", GetLastError());
    for (Root[0] = L'A'; Root[0] <= L'Z'; Root[0]++)
    {
        UINT Type = GetDriveTypeW(Root);

        if (Type != DRIVE_REMOVABLE && Type != DRIVE_CDROM)
            continue;
        SetErrorMode(SEM_FAILCRITICALERRORS);
        Result = GetDiskFreeSpaceExW(Root, NULL, &Size, NULL) ? ERROR_SUCCESS : GetLastError();
        SetErrorMode(0);
        if (Result == ERROR_SUCCESS)
            continue;

        Tested++;
        Box = NULL;
        Thread = CreateThread(NULL, 0, SizeThread, NULL, 0, NULL);
        ok(Thread != NULL, "no thread, error %lu\n", GetLastError());
        if (!Thread)
            break;
        while (MsgWaitForMultipleObjects(1, &Thread, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
        }
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        GetExitCodeThread(Thread, &Result);
        ok(Result != ERROR_SUCCESS, "%ls: a size for no disk\n", Root);
        ok(Box == NULL, "%ls: a message box opened\n", Root);
        CloseHandle(Thread);
    }
    if (!Tested)
        skip("no drive without a disk\n");
    UnhookWinEvent(Hook);
}
