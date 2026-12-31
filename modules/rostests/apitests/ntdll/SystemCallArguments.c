/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System calls with bad argument pointers fail, and int 2E returns no kernel address
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _CALL_RESULT
{
    NTSTATUS Status;
    ULONG Ecx;
    ULONG Edx;
} CALL_RESULT;

static volatile ULONG Steps;

static CALL_RESULT Call(ULONG Number, const void *Arguments)
{
    CALL_RESULT Result;

    __asm__ __volatile__("int $0x2e"
                         : "=a"(Result.Status), "=c"(Result.Ecx), "=d"(Result.Edx)
                         : "0"(Number), "2"(Arguments) : "memory", "cc");
    return Result;
}

static CALL_RESULT CallStepping(ULONG Number, const void *Arguments)
{
    CALL_RESULT Result;

    __asm__ __volatile__("pushfl\n\torl $0x100, (%%esp)\n\tpopfl\n\tint $0x2e\n\tnop"
                         : "=a"(Result.Status), "=c"(Result.Ecx), "=d"(Result.Edx)
                         : "0"(Number), "2"(Arguments) : "memory", "cc");
    return Result;
}

static LONG CALLBACK StopStepping(EXCEPTION_POINTERS *Pointers)
{
    if (Pointers->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;

    Steps++;
    Pointers->ContextRecord->EFlags &= ~0x100;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static void TestResult(const char *Name, CALL_RESULT Result, NTSTATUS Status, ULONG Highest)
{
    ok(Result.Status == Status, "%s: status 0x%lx, expected 0x%lx\n", Name, Result.Status, Status);
    ok(Result.Ecx <= Highest, "%s: ecx is 0x%lx\n", Name, Result.Ecx);
    ok(Result.Edx <= Highest, "%s: edx is 0x%lx\n", Name, Result.Edx);
}

START_TEST(SystemCallArguments)
{
    static const ULONG Outside[] = { 0x7FFF0000, 0x80000000, 0x80400000, 0xC0000000, 0xFFDFF000, 0xFFFFFFFC };
    LARGE_INTEGER Counter = { { 0 } };
    SYSTEM_INFO Info;
    BOOL Wow64 = FALSE;
    PVOID Handler;
    UCHAR *Stub, *Pages, *Freed;
    ULONG Number, Highest, Good[2], i;

    if (IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64)
    {
        skip("int 2E is not a system call under WOW64\n");
        return;
    }

    Stub = (UCHAR *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryPerformanceCounter");
    if (!Stub || Stub[0] != 0xB8)
    {
        skip("No system call number in the stub\n");
        return;
    }
    Number = *(ULONG UNALIGNED *)(Stub + 1);

    GetSystemInfo(&Info);
    Highest = (ULONG)Info.lpMaximumApplicationAddress;

    Pages = VirtualAlloc(NULL, 0x2000, MEM_RESERVE, PAGE_NOACCESS);
    Freed = VirtualAlloc(NULL, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!Pages || !Freed || !VirtualAlloc(Pages, 0x1000, MEM_COMMIT, PAGE_READWRITE))
    {
        skip("No memory\n");
        return;
    }
    VirtualFree(Freed, 0, MEM_RELEASE);

    Good[0] = (ULONG)&Counter;
    Good[1] = 0;
    TestResult("good", Call(Number, Good), STATUS_SUCCESS, Highest);
    ok(Counter.QuadPart != 0, "The counter was not written\n");

    TestResult("null", Call(Number, NULL), STATUS_ACCESS_VIOLATION, Highest);
    TestResult("freed", Call(Number, Freed), STATUS_ACCESS_VIOLATION, Highest);

    *(ULONG *)(Pages + 0xFFC) = (ULONG)&Counter;
    Counter.QuadPart = 0;
    TestResult("page end", Call(Number, Pages + 0xFFC), STATUS_ACCESS_VIOLATION, Highest);
    ok(Counter.QuadPart == 0, "The call ran with half of its arguments\n");

    for (i = 0; i < RTL_NUMBER_OF(Outside); i++)
    {
        CALL_RESULT Result = Call(Number, (const void *)Outside[i]);

        ok(Result.Status == STATUS_ACCESS_VIOLATION, "0x%lx: status 0x%lx\n", Outside[i], Result.Status);
    }

    Handler = AddVectoredExceptionHandler(TRUE, StopStepping);
    Counter.QuadPart = 0;
    TestResult("stepping", CallStepping(Number, Good), STATUS_SUCCESS, Highest);
    ok(Counter.QuadPart != 0, "The counter was not written\n");
    TestResult("stepping, null", CallStepping(Number, NULL), STATUS_ACCESS_VIOLATION, Highest);
    ok(Steps == 2, "%lu single steps\n", Steps);
    RemoveVectoredExceptionHandler(Handler);

    TestResult("good again", Call(Number, Good), STATUS_SUCCESS, Highest);
    VirtualFree(Pages, 0, MEM_RELEASE);
}
