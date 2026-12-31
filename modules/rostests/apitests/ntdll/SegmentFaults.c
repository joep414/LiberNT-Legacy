/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Segment faults of user code and bad selectors in a context end in the thread, not in the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "ldt_helper.h"

#define SELECTOR_DATA    0x0F
#define SELECTOR_EMPTY   0x17
#define SELECTOR_CODE    0x1F
#define SELECTOR_KERNEL  0x0B
#define CHILD_GOOD       0x600D
#define CHILD_ENDED      0x600E
#define CHILD_NO_LDT     0x600F
#define CHILD_OTHER_STUB 0x6010
#define LAST_CODE_PAGE   0x7FFDF
#define EFLAGS_NT        0x4000
#define EFLAGS_VM        0x20000

typedef struct _LANDING_REGISTERS
{
    ULONG Edi, Esi, Ebp, Esp, Ebx, Edx, Ecx, Eax;
} LANDING_REGISTERS;

typedef struct _FAR_POINTER
{
    ULONG Offset;
    USHORT Selector;
} FAR_POINTER;

static volatile BOOLEAN Armed;
static volatile BOOLEAN Faulted;
static ULONG GuardStack __attribute__((used));
static CONTEXT FaultContext;
static EXCEPTION_RECORD FaultRecord;

static CONTEXT Wanted;
static volatile ULONG LandedDs, LandedEs, LandedFs, LandedGs;
static LANDING_REGISTERS *volatile LandedRegisters;

void __cdecl CallGuarded(void (__cdecl *Code)(void *), void *Argument);
extern UCHAR GuardEnd[];
__asm__(
    ".globl _CallGuarded\n"
    "_CallGuarded:\n\t"
    "pushl %ebp\n\t"
    "pushl %ebx\n\t"
    "pushl %esi\n\t"
    "pushl %edi\n\t"
    "movl %esp, _GuardStack\n\t"
    "pushl 24(%esp)\n\t"
    "call *24(%esp)\n"
    ".globl _GuardEnd\n"
    "_GuardEnd:\n\t"
    "movl _GuardStack, %esp\n\t"
    "popl %edi\n\t"
    "popl %esi\n\t"
    "popl %ebx\n\t"
    "popl %ebp\n\t"
    "ret\n");

static LONG CALLBACK RecordFault(EXCEPTION_POINTERS *Pointers)
{
    if (!Armed) return EXCEPTION_CONTINUE_SEARCH;

    Armed = FALSE;
    Faulted = TRUE;
    FaultRecord = *Pointers->ExceptionRecord;
    FaultContext = *Pointers->ContextRecord;
    Pointers->ContextRecord->SegCs = 0x1B;
    Pointers->ContextRecord->SegDs = 0x23;
    Pointers->ContextRecord->SegEs = 0x23;
    Pointers->ContextRecord->SegSs = 0x23;
    Pointers->ContextRecord->EFlags &= ~EFLAGS_NT;
    Pointers->ContextRecord->Eip = (ULONG)GuardEnd;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static NTSTATUS RunFaulting(void (__cdecl *Code)(void *), void *Argument)
{
    Faulted = FALSE;
    Armed = TRUE;
    CallGuarded(Code, Argument);
    Armed = FALSE;
    return Faulted ? FaultRecord.ExceptionCode : STATUS_SUCCESS;
}

static void __cdecl LoadEs(void *Selector)
{
    __asm__ __volatile__("movw %w0, %%es" : : "r"(Selector));
}

static void __cdecl LoadSs(void *Selector)
{
    __asm__ __volatile__("movw %w0, %%ss" : : "r"(Selector));
}

static void __cdecl JumpFar(void *Target)
{
    __asm__ __volatile__("ljmpl *(%0)" : : "r"(Target) : "memory");
}

static void __cdecl CallCode(void *Code)
{
    ((void (*)(void))Code)();
}

static BOOL IsAccessViolation(NTSTATUS Status)
{
    return Status == STATUS_ACCESS_VIOLATION && FaultRecord.NumberParameters == 2 &&
           FaultRecord.ExceptionInformation[0] == 0 && FaultRecord.ExceptionInformation[1] == 0xFFFFFFFF;
}

static BOOL Child_NotPresentData(void)
{
    LdtSet(SELECTOR_DATA, LdtMakeEntry(0x10000, 0xFFF, LDT_TYPE_DATA, FALSE, TRUE, FALSE));
    return IsAccessViolation(RunFaulting(LoadEs, (void *)SELECTOR_DATA));
}

static BOOL Child_NotPresentStack(void)
{
    LdtSet(SELECTOR_DATA, LdtMakeEntry(0x10000, 0xFFF, LDT_TYPE_DATA, FALSE, TRUE, FALSE));
    return IsAccessViolation(RunFaulting(LoadSs, (void *)SELECTOR_DATA));
}

static BOOL Child_PrivilegedInSegment(void)
{
    FAR_POINTER Target = { 0, SELECTOR_CODE };
    UCHAR *Page = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);

    Page[0] = 0xFA;
    LdtSet(SELECTOR_CODE, LdtMakeEntry((ULONG)Page, 0xFFF, LDT_TYPE_CODE, TRUE, TRUE, FALSE));
    return RunFaulting(JumpFar, &Target) == STATUS_PRIVILEGED_INSTRUCTION &&
           (FaultContext.SegCs & 0xFFFF) == SELECTOR_CODE && FaultContext.Eip == 0;
}

static BOOL Child_PrivilegedFlat(void)
{
    UCHAR *Page = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);

    Page[0] = 0xFA;
    return RunFaulting(CallCode, Page) == STATUS_PRIVILEGED_INSTRUCTION && FaultContext.Eip == (ULONG)Page;
}

static BOOL Child_PrivilegedAtPageEnd(void)
{
    UCHAR *Pages = VirtualAlloc(NULL, 0x2000, MEM_RESERVE, PAGE_NOACCESS);

    VirtualAlloc(Pages, 0x1000, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    Pages[0xFFF] = 0xF4;
    return RunFaulting(CallCode, Pages + 0xFFF) == STATUS_PRIVILEGED_INSTRUCTION;
}

static BOOL Child_InvalidInSegment(void)
{
    FAR_POINTER Target = { 0, SELECTOR_CODE };
    UCHAR *Page = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);

    Page[0] = 0x0F;
    Page[1] = 0x0B;
    LdtSet(SELECTOR_CODE, LdtMakeEntry((ULONG)Page, 0xFFF, LDT_TYPE_CODE, TRUE, TRUE, FALSE));
    return RunFaulting(JumpFar, &Target) == STATUS_ILLEGAL_INSTRUCTION &&
           (FaultContext.SegCs & 0xFFFF) == SELECTOR_CODE && FaultContext.Eip == 0;
}

static BOOL Child_InvalidAtPageEnd(void)
{
    UCHAR *Pages = VirtualAlloc(NULL, 0x2000, MEM_RESERVE, PAGE_NOACCESS);

    VirtualAlloc(Pages, 0x1000, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    Pages[0xFFE] = 0x0F;
    Pages[0xFFF] = 0x0B;
    return RunFaulting(CallCode, Pages + 0xFFE) == STATUS_ILLEGAL_INSTRUCTION;
}

static void __cdecl ReturnFromTask(void *Argument)
{
    __asm__ __volatile__("pushfl\n\torl $0x4000, (%%esp)\n\tpopfl\n\tiretl" : : : "memory", "cc");
}

static BOOL Child_TaskReturn(void)
{
    return IsAccessViolation(RunFaulting(ReturnFromTask, NULL));
}

static BOOL Child_VdmControl(void)
{
    return NtVdmControl(VdmInitialize, NULL) == STATUS_ACCESS_DENIED &&
           NtVdmControl(VdmStartExecution, NULL) == STATUS_ACCESS_DENIED;
}

static __attribute__((noreturn, used)) void __cdecl Landed(void)
{
    BOOL Good = (LandedRegisters->Eax == Wanted.Eax) && (LandedRegisters->Ebx == Wanted.Ebx) &&
                (LandedRegisters->Ecx == Wanted.Ecx) && (LandedRegisters->Edx == Wanted.Edx) &&
                (LandedRegisters->Esi == Wanted.Esi) && (LandedRegisters->Edi == Wanted.Edi) &&
                (LandedRegisters->Ebp == Wanted.Ebp);

    Good = Good && ((LandedDs & 0xFFFF) == (Wanted.SegDs == SELECTOR_EMPTY ? 0 : Wanted.SegDs));
    Good = Good && ((LandedEs & 0xFFFF) == (Wanted.SegEs == SELECTOR_EMPTY ? 0 : Wanted.SegEs));
    Good = Good && ((LandedFs & 0xFFFF) == (Wanted.SegFs == SELECTOR_EMPTY ? 0 : Wanted.SegFs));
    if (Wanted.SegGs == SELECTOR_EMPTY) Good = Good && ((LandedGs & 0xFFFF) == 0);
    TerminateProcess(GetCurrentProcess(), Good ? CHILD_GOOD : 1);
    for (;;);
}

void Landing(void);
__asm__(
    ".globl _Landing\n"
    "_Landing:\n\t"
    "cld\n\t"
    "pushal\n\t"
    "movl %ds, %eax\n\t"
    "movl %es, %ebx\n\t"
    "movl %fs, %ecx\n\t"
    "movl %gs, %edx\n\t"
    "movl $0x23, %esi\n\t"
    "movw %si, %ds\n\t"
    "movw %si, %es\n\t"
    "movl $0x3B, %esi\n\t"
    "movw %si, %fs\n\t"
    "ljmpl $0x1B, $1f\n"
    "1:\n\t"
    "movl %eax, _LandedDs\n\t"
    "movl %ebx, _LandedEs\n\t"
    "movl %ecx, _LandedFs\n\t"
    "movl %edx, _LandedGs\n\t"
    "movl %esp, _LandedRegisters\n\t"
    "call _Landed\n\t"
    "int3\n");

static void PrepareContext(void)
{
    RtlCaptureContext(&Wanted);
    Wanted.ContextFlags = CONTEXT_FULL;
    Wanted.Esp = (Wanted.Esp - 0x400) & ~0xF;
    Wanted.Eip = (ULONG)Landing;
    Wanted.Eax = 0x11111111;
    Wanted.Ebx = 0x22222222;
    Wanted.Ecx = 0x33333333;
    Wanted.Edx = 0x44444444;
    Wanted.Esi = 0x55555555;
    Wanted.Edi = 0x66666666;
    Wanted.Ebp = 0x77777777;
    Wanted.SegCs = 0x1B;
    Wanted.SegDs = Wanted.SegEs = Wanted.SegSs = 0x23;
    Wanted.SegFs = 0x3B;
    Wanted.SegGs = 0;
}

static LONG CALLBACK CheckBadCode(EXCEPTION_POINTERS *Pointers)
{
    CONTEXT *Context = Pointers->ContextRecord;
    BOOL Good = Pointers->ExceptionRecord->ExceptionCode == STATUS_ACCESS_VIOLATION &&
                Context->Eax == Wanted.Eax && Context->Ebx == Wanted.Ebx && Context->Ecx == Wanted.Ecx &&
                Context->Edx == Wanted.Edx && Context->Esi == Wanted.Esi && Context->Edi == Wanted.Edi &&
                Context->Ebp == Wanted.Ebp && Context->Esp == Wanted.Esp && Context->Eip == Wanted.Eip;

    TerminateProcess(GetCurrentProcess(), Good ? CHILD_GOOD : 2);
    return EXCEPTION_CONTINUE_SEARCH;
}

static BOOL ContinueWith(ULONG FIELD_OFFSET_Segment, ULONG Selector)
{
    PrepareContext();
    *(DWORD *)((UCHAR *)&Wanted + FIELD_OFFSET_Segment) = Selector;
    NtContinue(&Wanted, FALSE);
    return FALSE;
}

static BOOL Child_ContinueDs(void) { return ContinueWith(FIELD_OFFSET(CONTEXT, SegDs), SELECTOR_EMPTY); }
static BOOL Child_ContinueEs(void) { return ContinueWith(FIELD_OFFSET(CONTEXT, SegEs), SELECTOR_EMPTY); }
static BOOL Child_ContinueFs(void) { return ContinueWith(FIELD_OFFSET(CONTEXT, SegFs), SELECTOR_EMPTY); }

static BOOL Child_ContinueGs(void)
{
    LdtSet(SELECTOR_CODE, LdtMakeEntry(0, LAST_CODE_PAGE, LDT_TYPE_CODE, TRUE, TRUE, TRUE));
    PrepareContext();
    Wanted.SegCs = SELECTOR_CODE;
    Wanted.SegGs = SELECTOR_EMPTY;
    NtContinue(&Wanted, FALSE);
    return FALSE;
}

static BOOL Child_ContinueCs(void)
{
    AddVectoredExceptionHandler(TRUE, CheckBadCode);
    return ContinueWith(FIELD_OFFSET(CONTEXT, SegCs), SELECTOR_EMPTY);
}

static BOOL Child_ContinueKernelCs(void)
{
    AddVectoredExceptionHandler(TRUE, CheckBadCode);
    return ContinueWith(FIELD_OFFSET(CONTEXT, SegCs), SELECTOR_KERNEL);
}

static BOOL Child_ContinueSs(void) { return ContinueWith(FIELD_OFFSET(CONTEXT, SegSs), SELECTOR_EMPTY); }

static BOOL Child_ContinueV86(void)
{
    PrepareContext();
    Wanted.EFlags |= EFLAGS_VM;
    NtContinue(&Wanted, FALSE);
    return FALSE;
}

static HANDLE WaitEvent;
static volatile BOOLEAN ThreadRuns;

static DWORD WINAPI SpinThread(void *Argument)
{
    ThreadRuns = TRUE;
    for (;;) YieldProcessor();
}

static DWORD WINAPI WaitThread(void *Argument)
{
    ThreadRuns = TRUE;
    NtWaitForSingleObject(WaitEvent, FALSE, NULL);
    return 0;
}

static BOOL SetOnThread(ULONG Offset, LPTHREAD_START_ROUTINE Routine)
{
    CONTEXT Context;
    HANDLE Thread;

    WaitEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ThreadRuns = FALSE;
    Thread = CreateThread(NULL, 0, Routine, NULL, 0, NULL);
    while (!ThreadRuns) SwitchToThread();

    if (SuspendThread(Thread) == (DWORD)-1) return FALSE;
    Context.ContextFlags = CONTEXT_FULL;
    if (!GetThreadContext(Thread, &Context)) return FALSE;
    *(DWORD *)((UCHAR *)&Context + Offset) = SELECTOR_EMPTY;
    if (!SetThreadContext(Thread, &Context)) return FALSE;
    SetEvent(WaitEvent);
    ResumeThread(Thread);
    WaitForSingleObject(Thread, 500);
    TerminateProcess(GetCurrentProcess(), CHILD_ENDED);
    return FALSE;
}

static BOOL Child_SetSpinDs(void) { return SetOnThread(FIELD_OFFSET(CONTEXT, SegDs), SpinThread); }
static BOOL Child_SetSpinFs(void) { return SetOnThread(FIELD_OFFSET(CONTEXT, SegFs), SpinThread); }
static BOOL Child_SetSpinCs(void) { return SetOnThread(FIELD_OFFSET(CONTEXT, SegCs), SpinThread); }
static BOOL Child_SetSpinSs(void) { return SetOnThread(FIELD_OFFSET(CONTEXT, SegSs), SpinThread); }
static BOOL Child_SetWaitDs(void) { return SetOnThread(FIELD_OFFSET(CONTEXT, SegDs), WaitThread); }
static BOOL Child_SetWaitFs(void) { return SetOnThread(FIELD_OFFSET(CONTEXT, SegFs), WaitThread); }
static BOOL Child_SetWaitCs(void) { return SetOnThread(FIELD_OFFSET(CONTEXT, SegCs), WaitThread); }
static BOOL Child_SetWaitSs(void) { return SetOnThread(FIELD_OFFSET(CONTEXT, SegSs), WaitThread); }

static volatile LONG StopWatching;
static volatile LONG WrongSelectors;
void WatchEs(void);
extern UCHAR WatchEsLoad[], WatchEsLoaded[];
__asm__(
    ".globl _WatchEs\n"
    "_WatchEs:\n\t"
    "pushl %ebx\n\t"
    "movl $0x0F, %ebx\n"
    ".globl _WatchEsLoad\n"
    "_WatchEsLoad:\n\t"
    "movw %bx, %es\n"
    ".globl _WatchEsLoaded\n"
    "_WatchEsLoaded:\n\t"
    "cmpl $0, _StopWatching\n\t"
    "jne 3f\n\t"
    "movl %es, %eax\n\t"
    "cmpw $0x0F, %ax\n\t"
    "je _WatchEsLoaded\n\t"
    "testw %ax, %ax\n\t"
    "je _WatchEsLoad\n\t"
    "cmpw $0x23, %ax\n\t"
    "je _WatchEsLoad\n\t"
    "lock incl _WrongSelectors\n\t"
    "jmp _WatchEsLoad\n"
    "3:\n\t"
    "movl $0x23, %eax\n\t"
    "movw %ax, %es\n\t"
    "popl %ebx\n\t"
    "ret\n");

static LONG CALLBACK SkipLoad(EXCEPTION_POINTERS *Pointers)
{
    if (Pointers->ContextRecord->Eip != (ULONG)WatchEsLoad) return EXCEPTION_CONTINUE_SEARCH;
    Pointers->ContextRecord->Eip = (ULONG)WatchEsLoaded;
    Pointers->ContextRecord->SegEs = 0x23;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static DWORD WINAPI WatchThread(void *Argument)
{
    ThreadRuns = TRUE;
    WatchEs();
    return 0;
}

static BOOL Child_EntryChanges(void)
{
    LDT_ENTRY Present = LdtMakeEntry(0x10000, 0xFFF, LDT_TYPE_DATA, TRUE, TRUE, FALSE);
    LDT_ENTRY Missing = LdtMakeEntry(0x10000, 0xFFF, LDT_TYPE_DATA, FALSE, TRUE, FALSE);
    HANDLE Thread;
    ULONG i;

    AddVectoredExceptionHandler(TRUE, SkipLoad);
    LdtSet(SELECTOR_DATA, Present);
    Thread = CreateThread(NULL, 0, WatchThread, NULL, 0, NULL);
    while (!ThreadRuns) SwitchToThread();
    for (i = 0; i < 10000; i++)
    {
        LdtSet(SELECTOR_DATA, Missing);
        LdtSet(SELECTOR_DATA, Present);
    }
    StopWatching = 1;
    WaitForSingleObject(Thread, INFINITE);
    return WrongSelectors == 0;
}

static NTSTATUS CounterWithDs(USHORT Selector)
{
    UCHAR *Stub = (UCHAR *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryPerformanceCounter");
    ULONG Number = *(ULONG *)(Stub + 1);
    PVOID SystemCall;
    static LARGE_INTEGER Counter;
    NTSTATUS Status;

    if (Stub[0] != 0xB8 || Stub[5] != 0xBA || Stub[10] != 0xFF || Stub[11] != 0x12)
        TerminateProcess(GetCurrentProcess(), CHILD_OTHER_STUB);
    SystemCall = **(PVOID **)(Stub + 6);

    __asm__ __volatile__(
        "pushl $0\n\t"
        "pushl %3\n\t"
        "pushl $0\n\t"
        "movw %w2, %%ds\n\t"
        "call *%%ecx\n\t"
        "movl $0x23, %%edx\n\t"
        "movw %%dx, %%ds\n\t"
        "addl $12, %%esp"
        : "=a"(Status), "+c"(SystemCall)
        : "S"((ULONG)Selector), "D"(&Counter), "0"(Number)
        : "edx", "memory", "cc");
    return Status;
}

static BOOL Child_SystemCallNullDs(void)
{
    return CounterWithDs(0) == STATUS_SUCCESS;
}

static BOOL Child_SystemCallSmallDs(void)
{
    LdtSet(SELECTOR_DATA, LdtMakeEntry(0x10000, 0xFFF, LDT_TYPE_DATA, TRUE, FALSE, FALSE));
    return CounterWithDs(SELECTOR_DATA) == STATUS_SUCCESS;
}

static const struct
{
    const char *Name;
    BOOL (*Run)(void);
    DWORD ExitCode;
    BOOLEAN NeedsLdt;
} Cases[] =
{
    { "notpresent-data",  Child_NotPresentData,      CHILD_GOOD, TRUE },
    { "notpresent-stack", Child_NotPresentStack,     CHILD_GOOD, TRUE },
    { "cli-segment",      Child_PrivilegedInSegment, CHILD_GOOD, TRUE },
    { "cli-flat",         Child_PrivilegedFlat,      CHILD_GOOD, FALSE },
    { "hlt-page-end",     Child_PrivilegedAtPageEnd, CHILD_GOOD, FALSE },
    { "ud2-segment",      Child_InvalidInSegment,    CHILD_GOOD, TRUE },
    { "ud2-page-end",     Child_InvalidAtPageEnd,    CHILD_GOOD, FALSE },
    { "task-return",      Child_TaskReturn,          CHILD_GOOD, FALSE },
    { "vdm-control",      Child_VdmControl,          CHILD_GOOD, FALSE },
    { "continue-v86",     Child_ContinueV86,         CHILD_GOOD, FALSE },
    { "continue-ds",      Child_ContinueDs,          CHILD_GOOD, FALSE },
    { "continue-es",      Child_ContinueEs,          CHILD_GOOD, FALSE },
    { "continue-fs",      Child_ContinueFs,          CHILD_GOOD, FALSE },
    { "continue-gs",      Child_ContinueGs,          CHILD_GOOD, TRUE },
    { "continue-cs",      Child_ContinueCs,          CHILD_GOOD, FALSE },
    { "continue-r0cs",    Child_ContinueKernelCs,    CHILD_GOOD, FALSE },
    { "continue-ss",      Child_ContinueSs,          STATUS_ACCESS_VIOLATION, FALSE },
    { "spin-ds",          Child_SetSpinDs,           CHILD_ENDED, FALSE },
    { "spin-fs",          Child_SetSpinFs,           CHILD_ENDED, FALSE },
    { "spin-cs",          Child_SetSpinCs,           STATUS_ACCESS_VIOLATION, FALSE },
    { "spin-ss",          Child_SetSpinSs,           STATUS_ACCESS_VIOLATION, FALSE },
    { "wait-ds",          Child_SetWaitDs,           0, FALSE },
    { "wait-fs",          Child_SetWaitFs,           0, FALSE },
    { "wait-cs",          Child_SetWaitCs,           0, FALSE },
    { "wait-ss",          Child_SetWaitSs,           0, FALSE },
    { "entry-changes",    Child_EntryChanges,        CHILD_GOOD, TRUE },
    { "syscall-null-ds",  Child_SystemCallNullDs,    CHILD_GOOD, FALSE },
    { "syscall-small-ds", Child_SystemCallSmallDs,   CHILD_GOOD, TRUE },
};

static void RunChild(ULONG Index)
{
    if (Cases[Index].NeedsLdt &&
        LdtSet(SELECTOR_DATA, LdtMakeEntry(0x10000, 0xFFF, LDT_TYPE_DATA, TRUE, TRUE, FALSE)) == STATUS_NOT_IMPLEMENTED)
    {
        TerminateProcess(GetCurrentProcess(), CHILD_NO_LDT);
    }

    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    AddVectoredExceptionHandler(TRUE, RecordFault);
    TerminateProcess(GetCurrentProcess(), Cases[Index].Run() ? CHILD_GOOD : 3);
}

static void RunCase(const char *Program, ULONG Index)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char CommandLine[MAX_PATH + 64];
    DWORD ExitCode, Wait;

    sprintf(CommandLine, "\"%s\" SegmentFaults child %lu", Program, Index);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "%s: CreateProcess failed with %lu\n", Cases[Index].Name, GetLastError());
        return;
    }

    Wait = WaitForSingleObject(Process.hProcess, 30000);
    ok(Wait == WAIT_OBJECT_0, "%s: the child does not end\n", Cases[Index].Name);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Process.hProcess, 4);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    if (ExitCode == CHILD_NO_LDT)
        skip("%s: the system has no local descriptor table\n", Cases[Index].Name);
    else if (ExitCode == CHILD_OTHER_STUB)
        skip("%s: the system call stub has another form\n", Cases[Index].Name);
    else if (Cases[Index].ExitCode)
        ok(ExitCode == Cases[Index].ExitCode, "%s: exit code 0x%lx, expected 0x%lx\n",
           Cases[Index].Name, ExitCode, Cases[Index].ExitCode);
    else
        ok(ExitCode == CHILD_ENDED || ExitCode == STATUS_ACCESS_VIOLATION, "%s: exit code 0x%lx\n",
           Cases[Index].Name, ExitCode);
}

START_TEST(SegmentFaults)
{
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);
    BOOL Wow64 = FALSE;
    ULONG Index;

    if (IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64)
    {
        skip("A 64-bit system has other selectors and no local descriptor table\n");
        return;
    }

    if (Count >= 4 && !strcmp(Arguments[2], "child"))
    {
        RunChild(strtoul(Arguments[3], NULL, 10));
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        if (Count >= 3 && strcmp(Arguments[2], Cases[Index].Name)) continue;
        trace("%s\n", Cases[Index].Name);
        RunCase(Arguments[0], Index);
    }
}
