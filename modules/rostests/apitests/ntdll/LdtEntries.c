/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Entries of the local descriptor table: checks, storage and lifetime
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "ldt_helper.h"

static void Test_DescriptorChecks(void)
{
    LDT_ENTRY First = LdtMakeEntry(0x10000, 0xFFFF, LDT_TYPE_DATA, TRUE, FALSE, FALSE);
    LDT_ENTRY Entry;

    ok_ntstatus(LdtSet(0x0F, First), STATUS_SUCCESS);
    ok_ntstatus(LdtSet(0x0F, LdtMakeEntry(0x10000000, 0xFFFFF, LDT_TYPE_DATA, TRUE, TRUE, TRUE)), STATUS_INVALID_LDT_DESCRIPTOR);
    ok_ntstatus(LdtSet(0x0F, LdtMakeEntry(0x80000000, 0xFFF, LDT_TYPE_DATA, TRUE, TRUE, FALSE)), STATUS_INVALID_LDT_DESCRIPTOR);
    ok_ntstatus(LdtQuery(0x0F, &Entry), STATUS_SUCCESS);
    ok(!memcmp(&Entry, &First, sizeof(Entry)), "A refused entry replaced the first one\n");
    ok_ntstatus(LdtSet(0x0F, LdtMakeEntry(0x7FFE0000, 0xFFF, LDT_TYPE_DATA, TRUE, TRUE, FALSE)), STATUS_SUCCESS);
}

#define CHILD_FAILED 0xFFFFFFFF

static LDT_ENTRY SmallEntry(void)
{
    return LdtMakeEntry(0x10000, 0xFFF, LDT_TYPE_DATA, TRUE, TRUE, FALSE);
}

static HANDLE StartChild(const char *Mode, HANDLE Event)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char CommandLine[MAX_PATH + 64];
    char **Arguments;

    winetest_get_mainargs(&Arguments);
    sprintf(CommandLine, "\"%s\" LdtEntries %s %lu", Arguments[0], Mode, (ULONG)(ULONG_PTR)Event);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process)) return NULL;
    CloseHandle(Process.hThread);
    return Process.hProcess;
}

static DWORD RunChild(const char *Mode)
{
    HANDLE Process = StartChild(Mode, NULL);
    DWORD ExitCode = CHILD_FAILED;

    if (!Process) return CHILD_FAILED;
    if (WaitForSingleObject(Process, 30000) == WAIT_OBJECT_0) GetExitCodeProcess(Process, &ExitCode);
    CloseHandle(Process);
    return ExitCode;
}

static SIZE_T NonPagedUsage(void)
{
    VM_COUNTERS Counters;

    memset(&Counters, 0, sizeof(Counters));
    NtQueryInformationProcess(NtCurrentProcess(), ProcessVmCounters, &Counters, sizeof(Counters), NULL);
    return Counters.QuotaNonPagedPoolUsage;
}

static ULONG Child_Cleared(void)
{
    LDT_ENTRY Entry, None;
    ULONG Selector, NonZero = 0;

    memset(&None, 0, sizeof(None));
    if (LdtSet(0xFFFF, SmallEntry())) return CHILD_FAILED;
    for (Selector = 0x0F; Selector < 0xFFFF; Selector += 8)
    {
        if (LdtQuery((USHORT)Selector, &Entry)) return CHILD_FAILED;
        if (memcmp(&Entry, &None, sizeof(Entry))) NonZero++;
    }
    return NonZero;
}

static ULONG Child_Quota(void)
{
    SIZE_T Before = NonPagedUsage(), First, Second;

    if (LdtSet(0xFFFF, SmallEntry())) return CHILD_FAILED;
    First = NonPagedUsage();
    if (LdtSet(0xFFFF, SmallEntry())) return CHILD_FAILED;
    Second = NonPagedUsage();
    return (Second == First) ? (ULONG)(First - Before) : CHILD_FAILED;
}

static ULONG Child_Refused(void)
{
    LDT_ENTRY First = SmallEntry(), Entry;
    QUOTA_LIMITS Limits;
    NTSTATUS Status;

    if (LdtSet(0x0F, First)) return CHILD_FAILED;
    if (NtQueryInformationProcess(NtCurrentProcess(), ProcessQuotaLimits, &Limits, sizeof(Limits), NULL)) return 2;
    Limits.NonPagedPoolLimit = NonPagedUsage() + 0x1000;
    Status = NtSetInformationProcess(NtCurrentProcess(), ProcessQuotaLimits, &Limits, sizeof(Limits));
    if (Status) return 2;
    if (NT_SUCCESS(LdtSet(0xFFFF, First))) return 3;
    if (LdtQuery(0x0F, &Entry) || memcmp(&Entry, &First, sizeof(Entry))) return 4;
    return 1;
}

static volatile LONG EntriesSet, EntriesSeen;
static volatile ULONG Loaded[16], Limits[16];

static DWORD WINAPI LimitThread(void *Argument)
{
    ULONG Index, Limit;
    UCHAR Valid;

    InterlockedExchange(&EntriesSeen, 0);
    for (Index = 0; Index < 16; Index++)
    {
        while (EntriesSet <= (LONG)Index) YieldProcessor();
        Limit = 0;
        __asm__ __volatile__("lsl %2, %0\n\tsetz %1" : "+r"(Limit), "=q"(Valid) : "r"((Index << 12) | 0xFFF) : "cc");
        Loaded[Index] = Valid;
        Limits[Index] = Limit;
        InterlockedExchange(&EntriesSeen, Index + 1);
    }
    return 0;
}

static void Test_OtherProcessors(void)
{
    SYSTEM_INFO Info;
    HANDLE Thread;
    ULONG Index, Good = 0;

    GetSystemInfo(&Info);
    if (Info.dwNumberOfProcessors < 2)
    {
        skip("Needs two processors\n");
        return;
    }

    InterlockedExchange(&EntriesSeen, -1);
    SetThreadAffinityMask(GetCurrentThread(), 1);
    Thread = CreateThread(NULL, 0, LimitThread, NULL, CREATE_SUSPENDED, NULL);
    SetThreadAffinityMask(Thread, 2);
    SetThreadPriority(Thread, THREAD_PRIORITY_HIGHEST);
    ResumeThread(Thread);
    while (EntriesSeen) YieldProcessor();

    for (Index = 0; Index < 16; Index++)
    {
        ok_ntstatus(LdtSet((USHORT)((Index << 12) | 0xFFF), SmallEntry()), STATUS_SUCCESS);
        InterlockedExchange(&EntriesSet, Index + 1);
        while (EntriesSeen <= (LONG)Index) YieldProcessor();
        if (Loaded[Index] && Limits[Index] == 0xFFF) Good++;
    }
    ok(Good == 16, "The other processor saw %lu of 16 new entries\n", Good);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    SetThreadAffinityMask(GetCurrentThread(), Info.dwActiveProcessorMask);
}

static ULONG NonPagedPages(void)
{
    SYSTEM_PERFORMANCE_INFORMATION Performance;

    memset(&Performance, 0, sizeof(Performance));
    NtQuerySystemInformation(SystemPerformanceInformation, &Performance, sizeof(Performance), NULL);
    return Performance.NonPagedPoolPages;
}

static void Test_Lifetime(void)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    HANDLE Event = CreateEventW(&Inherit, FALSE, FALSE, NULL);
    ULONG Before, After, Index;
    HANDLE Process;

    RunChild("exit");
    Before = NonPagedPages();
    for (Index = 0; Index < 64; Index++)
    {
        Process = StartChild((Index & 1) ? "wait" : "exit", Event);
        if (!Process)
        {
            ok(FALSE, "Child %lu does not start\n", Index);
            break;
        }
        if (Index & 1)
        {
            ok(WaitForSingleObject(Event, 30000) == WAIT_OBJECT_0, "Child %lu is not ready\n", Index);
            TerminateProcess(Process, 0);
        }
        ok(WaitForSingleObject(Process, 30000) == WAIT_OBJECT_0, "Child %lu does not end\n", Index);
        CloseHandle(Process);
    }
    After = NonPagedPages();
    ok(After < Before + 128, "Nonpaged pool grew from %lu to %lu pages\n", Before, After);
    CloseHandle(Event);
}

static BOOL RunMode(void)
{
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);
    ULONG Result;

    if (Count < 4) return FALSE;
    if (!strcmp(Arguments[2], "cleared")) Result = Child_Cleared();
    else if (!strcmp(Arguments[2], "quota")) Result = Child_Quota();
    else if (!strcmp(Arguments[2], "refused")) Result = Child_Refused();
    else
    {
        Result = LdtSet(0xFFFF, SmallEntry());
        if (!strcmp(Arguments[2], "wait"))
        {
            SetEvent((HANDLE)(ULONG_PTR)strtoul(Arguments[3], NULL, 10));
            Sleep(INFINITE);
        }
    }
    TerminateProcess(GetCurrentProcess(), Result);
    return TRUE;
}

START_TEST(LdtEntries)
{
    NTSTATUS Status;
    ULONG Result;

    if (RunMode()) return;

    Status = LdtSet(0x0F, LdtMakeEntry(0x10000, 0xFFFF, LDT_TYPE_DATA, TRUE, FALSE, FALSE));
    if (Status == STATUS_NOT_IMPLEMENTED)
    {
        skip("The system has no local descriptor table\n");
        return;
    }

    Test_DescriptorChecks();

    Result = RunChild("cleared");
    ok(Result == 0, "%lu entries nobody set are not empty\n", Result);
    Result = RunChild("quota");
    ok(Result == 0x10000, "The table was charged as 0x%lx bytes\n", Result);
    Result = RunChild("refused");
    if (Result == 2)
        skip("The quota limit cannot be set\n");
    else
        ok(Result == 1, "Refused growth: result %lu\n", Result);
    Test_OtherProcessors();
    Test_Lifetime();
}
