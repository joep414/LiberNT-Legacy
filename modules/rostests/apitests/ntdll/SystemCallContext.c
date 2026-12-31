/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The registers of a thread inside a system call hold no kernel address and can be set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define THREAD_RESULT 0x600D

typedef struct _WAIT_EVENTS
{
    HANDLE Ready;
    HANDLE Go;
} WAIT_EVENTS;

static DWORD WINAPI Wait(PVOID Argument)
{
    WAIT_EVENTS *Events = Argument;
    ULONG i;

    if (SignalObjectAndWait(Events->Ready, Events->Go, 30000, FALSE) != WAIT_OBJECT_0) return 1;

    for (i = 0; i < 1000; i++) NtYieldExecution();
    return THREAD_RESULT;
}

static void TestRegisters(const char *Name, HANDLE Thread, ULONG Highest)
{
    CONTEXT Context;
    NTSTATUS Status;

    memset(&Context, 0xEE, sizeof(Context));
    Context.ContextFlags = CONTEXT_INTEGER;
    Status = NtGetContextThread(Thread, &Context);
    ok(Status == STATUS_SUCCESS, "%s: status 0x%lx\n", Name, Status);
    ok(Context.Ecx <= Highest, "%s: ecx is 0x%lx\n", Name, Context.Ecx);
    ok(Context.Edx <= Highest, "%s: edx is 0x%lx\n", Name, Context.Edx);
}

START_TEST(SystemCallContext)
{
    WAIT_EVENTS Events;
    SYSTEM_INFO Info;
    CONTEXT Context;
    HANDLE Thread;
    NTSTATUS Status;
    DWORD Result = 0;
    ULONG Highest;

    GetSystemInfo(&Info);
    Highest = (ULONG)Info.lpMaximumApplicationAddress;

    TestRegisters("own thread", NtCurrentThread(), Highest);

    Events.Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Events.Go = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, Wait, &Events, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread) return;
    ok(WaitForSingleObject(Events.Ready, 30000) == WAIT_OBJECT_0, "The thread did not start\n");
    Sleep(100);

    TestRegisters("waiting thread", Thread, Highest);

    memset(&Context, 0, sizeof(Context));
    Context.ContextFlags = CONTEXT_INTEGER;
    Status = NtGetContextThread(Thread, &Context);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    Context.Ecx = 0x41414141;
    Context.Edx = 0x42424242;
    Status = NtSetContextThread(Thread, &Context);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    Context.Ecx = Context.Edx = 0;
    Status = NtGetContextThread(Thread, &Context);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(Context.Ecx == 0x41414141, "ecx is 0x%lx\n", Context.Ecx);
    ok(Context.Edx == 0x42424242, "edx is 0x%lx\n", Context.Edx);

    SetEvent(Events.Go);
    ok(WaitForSingleObject(Thread, 30000) == WAIT_OBJECT_0, "The thread did not end\n");
    GetExitCodeThread(Thread, &Result);
    ok(Result == THREAD_RESULT, "The thread ended with 0x%lx\n", Result);

    CloseHandle(Thread);
    CloseHandle(Events.Ready);
    CloseHandle(Events.Go);
}
