/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Faults, APCs and returns of a thread that runs 16-bit code on a 16-bit stack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "ldt_helper.h"

#define SELECTOR_CODE16  0x0F
#define SELECTOR_STACK16 0x17
#define SELECTOR_EMPTY   0x1F
#define SELECTOR_ABSENT  0x27
#define FLAT_CODE        0x1B
#define FLAT_DATA        0x23
#define STACK_LOW_HALF   0xF000
#define STACK_HIGH_HALF  0x12340000
#define STACK_POINTER    (STACK_HIGH_HALF | STACK_LOW_HALF)
#define CHILD_GOOD       0x600D
#define CHILD_NO_LDT     0x600F
#define CHILD_OTHER_STUB 0x6010
#define EFLAGS_TRACE     0x100
#define REPEAT_RETURNS   200

typedef struct _REGISTERS16
{
    ULONG Eax, Ebx, Ecx, Edx, Esi, Edi, Ebp;
} REGISTERS16;

C_ASSERT(FIELD_OFFSET(TEB, SystemReserved1) == 0x10C);

static struct
{
    ULONG Offset;
    USHORT Selector;
} Target __attribute__((used)) = { 0, SELECTOR_CODE16 };

static const REGISTERS16 Pattern = { 0x11111111, 0x22222222, 0x33333333, 0x44444444, 0x55555555, 0x66666666, 0x77777777 };
static REGISTERS16 In __attribute__((used));
static REGISTERS16 Out __attribute__((used));
static ULONG OutEsp __attribute__((used));
static ULONG Saved32 __attribute__((used));
volatile BOOLEAN ForeignStack __attribute__((used));
volatile ULONG StackPointer32 __attribute__((used));
static CONTEXT Context16 __attribute__((used));
NTSTATUS (NTAPI *volatile ContinueRoutine)(PCONTEXT, BOOLEAN) __attribute__((used));
static PUCHAR Area;
static PUCHAR Code;

static ULONG Skip;
static volatile ULONG FaultCount;
static ULONG_PTR HandlerStack;
static CONTEXT FaultContext;
static EXCEPTION_RECORD FaultRecord;
static ULONG_PTR ApcStack;
static ULONG ApcCount;

void __cdecl Run16(void);
void __cdecl RunContext16(void);
extern UCHAR Left16[];
__asm__(
    ".globl _Run16\n"
    "_Run16:\n\t"
    "pushl %ebp\n\t"
    "pushl %ebx\n\t"
    "pushl %esi\n\t"
    "pushl %edi\n\t"
    "movl %esp, _Saved32\n\t"
    "movl %esp, %eax\n\t"
    "cmpb $0, _ForeignStack\n\t"
    "je 1f\n\t"
    "movl _StackPointer32, %eax\n"
    "1:\n\t"
    "movl %eax, %fs:0x10C\n\t"
    "movl _In, %eax\n\t"
    "movl _In+4, %ebx\n\t"
    "movl _In+8, %ecx\n\t"
    "movl _In+12, %edx\n\t"
    "movl _In+16, %esi\n\t"
    "movl _In+20, %edi\n\t"
    "movl _In+24, %ebp\n\t"
    "movw _Stack16Selector, %ss\n\t"
    "movl _Stack16Pointer, %esp\n\t"
    "ljmpl *_Target\n"
    ".globl _RunContext16\n"
    "_RunContext16:\n\t"
    "pushl %ebp\n\t"
    "pushl %ebx\n\t"
    "pushl %esi\n\t"
    "pushl %edi\n\t"
    "movl %esp, _Saved32\n\t"
    "movl %esp, %fs:0x10C\n\t"
    "pushl $1\n\t"
    "pushl $_Context16\n\t"
    "call *_ContinueRoutine\n"
    ".globl _Left16\n"
    "_Left16:\n\t"
    "movl %eax, _Out\n\t"
    "movl %ebx, _Out+4\n\t"
    "movl %ecx, _Out+8\n\t"
    "movl %edx, _Out+12\n\t"
    "movl %esi, _Out+16\n\t"
    "movl %edi, _Out+20\n\t"
    "movl %ebp, _Out+24\n\t"
    "movl %esp, _OutEsp\n\t"
    "movl $0x23, %eax\n\t"
    "movw %ax, %ss\n\t"
    "movl _Saved32, %esp\n\t"
    "movl $0, %fs:0x10C\n\t"
    "popl %edi\n\t"
    "popl %esi\n\t"
    "popl %ebx\n\t"
    "popl %ebp\n\t"
    "ret\n"
    ".section .rdata,\"dr\"\n"
    "_Stack16Selector: .long 0x17\n"
    "_Stack16Pointer: .long 0x1234F000\n"
    ".text\n");

static void Emit(const void *Bytes, ULONG Length)
{
    memcpy(Code, Bytes, Length);
    Code += Length;
}

static void EmitLeave(void)
{
    UCHAR Jump[8] = { 0x66, 0xEA };

    *(PULONG)(Jump + 2) = (ULONG)Left16;
    *(PUSHORT)(Jump + 6) = FLAT_CODE;
    Emit(Jump, sizeof(Jump));
}

static void EmitReadStackPointer(void)
{
    static const UCHAR Bytes[] = { 0x66, 0x89, 0xE0 };

    Emit(Bytes, sizeof(Bytes));
}

static BOOL Setup16(void)
{
    Area = VirtualAlloc(NULL, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (Area == NULL) return FALSE;
    Code = Area;
    In = Pattern;
    ContinueRoutine = NtContinue;
    return NT_SUCCESS(LdtSet(SELECTOR_CODE16, LdtMakeEntry((ULONG)Area, 0xFFFF, LDT_TYPE_CODE, TRUE, FALSE, FALSE))) &&
           NT_SUCCESS(LdtSet(SELECTOR_STACK16, LdtMakeEntry((ULONG)Area, 0xFFFF, LDT_TYPE_DATA, TRUE, FALSE, FALSE)));
}

static BOOL OnOwnStack(ULONG_PTR Address)
{
    return Address > (ULONG_PTR)NtCurrentTeb()->NtTib.StackLimit && Address < Saved32;
}

static LONG CALLBACK FaultHandler(EXCEPTION_POINTERS *Pointers)
{
    PCONTEXT Context = Pointers->ContextRecord;
    ULONG Local = 0;

    if ((Context->SegSs & 0xFFFF) == FLAT_DATA) return EXCEPTION_CONTINUE_SEARCH;

    FaultCount++;
    HandlerStack = (ULONG_PTR)&Local;
    FaultRecord = *Pointers->ExceptionRecord;
    FaultContext = *Context;
    if ((Context->SegCs & 0xFFFF) == SELECTOR_CODE16 && (Context->SegSs & 0xFFFF) == SELECTOR_STACK16)
    {
        Context->Eip += Skip;
        Context->EFlags &= ~EFLAGS_TRACE;
    }
    else
    {
        Context->SegCs = FLAT_CODE;
        Context->SegSs = FLAT_DATA;
        Context->Esp = Saved32;
        Context->Eip = (ULONG)Left16;
    }
    return EXCEPTION_CONTINUE_EXECUTION;
}

typedef struct _FAULT_CASE
{
    const char *Name;
    UCHAR Bytes[12];
    UCHAR Length;
    UCHAR Eip;
    UCHAR Skip;
    BOOLEAN ChangesEax;
    NTSTATUS Status;
} FAULT_CASE;

static const FAULT_CASE Faults[] =
{
    { "int-21",      { 0xCD, 0x21 }, 2, 0, 2, FALSE, STATUS_ACCESS_VIOLATION },
    { "cli",         { 0xFA }, 1, 0, 1, FALSE, STATUS_PRIVILEGED_INSTRUCTION },
    { "divide",      { 0xD4, 0x00 }, 2, 0, 2, FALSE, STATUS_INTEGER_DIVIDE_BY_ZERO },
    { "breakpoint",  { 0xCC }, 1, 0, 1, FALSE, STATUS_BREAKPOINT },
    { "overflow",    { 0xB0, 0x7F, 0x04, 0x01, 0xCE }, 5, 5, 0, TRUE, STATUS_INTEGER_OVERFLOW },
    { "bound",       { 0x36, 0x62, 0x06, 0x00, 0x20 }, 5, 0, 5, FALSE, STATUS_ARRAY_BOUNDS_EXCEEDED },
    { "ud2",         { 0x0F, 0x0B }, 2, 0, 2, FALSE, STATUS_ILLEGAL_INSTRUCTION },
    { "page-fault",  { 0xA0, 0x10, 0x00 }, 3, 0, 3, FALSE, STATUS_ACCESS_VIOLATION },
    { "single-step", { 0x9C, 0x58, 0x0D, 0x00, 0x01, 0x50, 0x9D, 0x90, 0x90 }, 9, 8, 0, TRUE, STATUS_SINGLE_STEP },
};

#define CHECK(Condition) do { if (!(Condition)) { printf("Code16 line %d: %s\n", __LINE__, #Condition); Good = FALSE; } } while (0)

static BOOL RunFault(ULONG Index)
{
    const FAULT_CASE *Fault = &Faults[Index];
    BOOL Good = TRUE;

    Emit(Fault->Bytes, Fault->Length);
    EmitLeave();
    Skip = Fault->Skip;
    AddVectoredExceptionHandler(TRUE, FaultHandler);
    Run16();

    CHECK(FaultCount == 1);
    CHECK(FaultRecord.ExceptionCode == Fault->Status);
    CHECK((FaultContext.SegCs & 0xFFFF) == SELECTOR_CODE16 && FaultContext.Eip == Fault->Eip);
    CHECK((FaultContext.SegSs & 0xFFFF) == SELECTOR_STACK16 && LOWORD(FaultContext.Esp) == STACK_LOW_HALF);
    CHECK((FaultContext.SegDs & 0xFFFF) == FLAT_DATA && FaultContext.Ebx == Pattern.Ebx && FaultContext.Ebp == Pattern.Ebp);
    CHECK(OnOwnStack(HandlerStack));
    if (Fault->ChangesEax) Out.Eax = Pattern.Eax;
    CHECK(!memcmp(&Out, &Pattern, sizeof(Out)));
    CHECK(LOWORD(OutEsp) == STACK_LOW_HALF);
    return Good;
}

static BOOL RunFrameHandler(ULONG Unused)
{
    static const UCHAR Bytes[] = { 0xCD, 0x21 };
    volatile BOOLEAN Caught = FALSE;

    Emit(Bytes, sizeof(Bytes));
    EmitLeave();
    _SEH2_TRY
    {
        Run16();
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == STATUS_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        Caught = TRUE;
    }
    _SEH2_END;
    return Caught;
}

static BOOL RunWithStack(ULONG Kind)
{
    static const UCHAR Bytes[] = { 0xCD, 0x21 };

    Emit(Bytes, sizeof(Bytes));
    EmitLeave();
    Skip = sizeof(Bytes);
    ForeignStack = TRUE;
    if (Kind == 1) StackPointer32 = 0x80500000;
    if (Kind == 2) StackPointer32 = (ULONG)VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_READWRITE) + 0x8000;
    AddVectoredExceptionHandler(TRUE, FaultHandler);
    Run16();
    return FALSE;
}

static VOID NTAPI ApcRoutine(PVOID Argument1, PVOID Argument2, PVOID Argument3)
{
    ULONG Local = 0;

    ApcStack = (ULONG_PTR)&Local;
    if (Argument1 == (PVOID)1 && Argument2 == (PVOID)2 && Argument3 == (PVOID)3) ApcCount++;
}

static void MakeContext16(void)
{
    Context16.ContextFlags = CONTEXT_FULL;
    RtlCaptureContext(&Context16);
    Context16.ContextFlags = CONTEXT_FULL;
    Context16.SegCs = SELECTOR_CODE16;
    Context16.Eip = 0;
    Context16.SegSs = SELECTOR_STACK16;
    Context16.Esp = STACK_POINTER;
    Context16.Eax = Pattern.Eax;
    Context16.Ebx = Pattern.Ebx;
    Context16.Ecx = Pattern.Ecx;
    Context16.Edx = Pattern.Edx;
    Context16.Esi = Pattern.Esi;
    Context16.Edi = Pattern.Edi;
    Context16.Ebp = Pattern.Ebp;
}

static BOOL RunApc(ULONG Unused)
{
    BOOL Good = TRUE;

    EmitLeave();
    MakeContext16();
    CHECK(NT_SUCCESS(NtQueueApcThread(NtCurrentThread(), (PVOID)ApcRoutine, (PVOID)1, (PVOID)2, (PVOID)3)));
    RunContext16();
    CHECK(ApcCount == 1);
    CHECK(OnOwnStack(ApcStack));
    CHECK(!memcmp(&Out, &Pattern, sizeof(Out)));
    CHECK(LOWORD(OutEsp) == STACK_LOW_HALF);
    return Good;
}

static BOOL RunStackAfterInterrupt(ULONG Unused)
{
    UCHAR Compare[] = { 0x66, 0x3D, 0, 0, 0, 0, 0x75, 0x0E };
    UCHAR Wait[] = { 0x67, 0x66, 0xA1, 0, 0, 0, 0, 0x66, 0x39, 0xD8, 0x72, 0xE9 };
    static const UCHAR Pad[] = { 0x90, 0x90 };
    BOOL Good = TRUE;

    *(PULONG)(Compare + 2) = STACK_POINTER;
    *(PULONG)(Wait + 3) = (ULONG)&SharedUserData->TickCount.LowPart;
    EmitReadStackPointer();
    Emit(Compare, sizeof(Compare));
    Emit(Wait, sizeof(Wait));
    Emit(Pad, sizeof(Pad));
    EmitReadStackPointer();
    EmitLeave();
    In.Ebx = SharedUserData->TickCount.LowPart + 20;
    Run16();
    if (Out.Eax != STACK_POINTER) printf("Code16: the stack pointer is 0x%lx\n", Out.Eax);
    CHECK(Out.Eax == STACK_POINTER);
    CHECK(SharedUserData->TickCount.LowPart >= In.Ebx);
    return Good;
}

static BOOL RunStackAfterException(ULONG Unused)
{
    static const UCHAR Bytes[] = { 0x0F, 0x0B };
    BOOL Good = TRUE;

    Emit(Bytes, sizeof(Bytes));
    EmitReadStackPointer();
    EmitLeave();
    Skip = sizeof(Bytes);
    AddVectoredExceptionHandler(TRUE, FaultHandler);
    Run16();
    if (Out.Eax != STACK_POINTER) printf("Code16: the stack pointer is 0x%lx\n", Out.Eax);
    CHECK(FaultCount == 1 && FaultContext.Esp == STACK_POINTER);
    CHECK(Out.Eax == STACK_POINTER);
    return Good;
}

static BOOL RunSystemCall(ULONG Unused)
{
    UCHAR Bytes[] = { 0x66, 0xB8, 0, 0, 0, 0, 0xCD, 0x2E };
    const UCHAR *Stub = (const UCHAR *)NtTestAlert;
    BOOL Good = TRUE;

    if (Stub[0] != 0xB8) TerminateProcess(GetCurrentProcess(), CHILD_OTHER_STUB);
    *(PULONG)(Bytes + 2) = *(const ULONG *)(Stub + 1);
    Emit(Bytes, sizeof(Bytes));
    EmitLeave();
    Run16();
    if (OutEsp != STACK_POINTER) printf("Code16: the stack pointer is 0x%lx\n", OutEsp);
    CHECK(Out.Eax == STATUS_SUCCESS);
    CHECK(OutEsp == STACK_POINTER);
    CHECK(Out.Ebx == Pattern.Ebx && Out.Esi == Pattern.Esi && Out.Edi == Pattern.Edi && Out.Ebp == Pattern.Ebp);
    CHECK(Out.Ecx < 0x80000000 && Out.Edx < 0x80000000);
    return Good;
}

static BOOL RunBadReturn(ULONG Kind)
{
    BOOL Good = TRUE;
    ULONG i;

    EmitLeave();
    LdtSet(SELECTOR_ABSENT, LdtMakeEntry((ULONG)Area, 0xFFFF, (Kind & 1) ? LDT_TYPE_DATA : LDT_TYPE_CODE, FALSE, FALSE, FALSE));
    AddVectoredExceptionHandler(TRUE, FaultHandler);
    for (i = 0; i < REPEAT_RETURNS && Good; i++)
    {
        MakeContext16();
        if (Kind & 1)
            Context16.SegSs = (Kind & 2) ? SELECTOR_ABSENT : SELECTOR_EMPTY;
        else
            Context16.SegCs = (Kind & 2) ? SELECTOR_ABSENT : SELECTOR_EMPTY;
        FaultCount = 0;
        Skip = 0;
        if (Kind & 1) Context16.SegCs = SELECTOR_CODE16;
        RunContext16();
        CHECK(FaultCount == 1 && FaultRecord.ExceptionCode == STATUS_ACCESS_VIOLATION);
        CHECK(FaultContext.Eip == 0 && FaultContext.Esp == STACK_POINTER);
        CHECK(OnOwnStack(HandlerStack));
        CHECK(!memcmp(&Out, &Pattern, sizeof(Out)));
    }
    return Good;
}

static DWORD WINAPI SpinThread(PVOID Unused)
{
    Run16();
    return Out.Ebx == Pattern.Ebx ? 1 : 2;
}

static BOOL RunThreadContext(ULONG Unused)
{
    static const UCHAR Bytes[] = { 0xEB, 0xFE };
    CONTEXT Context;
    BOOL Good = TRUE;
    DWORD ExitCode = 0;
    HANDLE Thread;

    Emit(Bytes, sizeof(Bytes));
    EmitLeave();
    Thread = CreateThread(NULL, 0, SpinThread, NULL, 0, NULL);
    Sleep(200);
    CHECK(SuspendThread(Thread) == 0);
    memset(&Context, 0, sizeof(Context));
    Context.ContextFlags = CONTEXT_FULL;
    CHECK(GetThreadContext(Thread, &Context));
    CHECK((Context.SegCs & 0xFFFF) == SELECTOR_CODE16 && Context.Eip == 0);
    CHECK((Context.SegSs & 0xFFFF) == SELECTOR_STACK16 && Context.Esp == STACK_POINTER);
    Context.Eip = sizeof(Bytes);
    CHECK(SetThreadContext(Thread, &Context));
    ResumeThread(Thread);
    CHECK(WaitForSingleObject(Thread, 10000) == WAIT_OBJECT_0);
    GetExitCodeThread(Thread, &ExitCode);
    CHECK(ExitCode == 1 && OutEsp == STACK_POINTER);
    return Good;
}

static const struct
{
    const char *Name;
    BOOL (*Run)(ULONG);
    ULONG Argument;
    DWORD ExitCode;
} Cases[] =
{
    { "int-21",             RunFault, 0, CHILD_GOOD },
    { "cli",                RunFault, 1, CHILD_GOOD },
    { "divide",             RunFault, 2, CHILD_GOOD },
    { "breakpoint",         RunFault, 3, CHILD_GOOD },
    { "overflow",           RunFault, 4, CHILD_GOOD },
    { "bound",              RunFault, 5, CHILD_GOOD },
    { "ud2",                RunFault, 6, CHILD_GOOD },
    { "page-fault",         RunFault, 7, CHILD_GOOD },
    { "single-step",        RunFault, 8, CHILD_GOOD },
    { "frame-handler",      RunFrameHandler, 0, CHILD_GOOD },
    { "no-stack",           RunWithStack, 0, STATUS_ACCESS_VIOLATION },
    { "kernel-stack",       RunWithStack, 1, STATUS_ACCESS_VIOLATION },
    { "unmapped-stack",     RunWithStack, 2, STATUS_ACCESS_VIOLATION },
    { "apc",                RunApc, 0, CHILD_GOOD },
    { "esp-interrupt",      RunStackAfterInterrupt, 0, CHILD_GOOD },
    { "esp-exception",      RunStackAfterException, 0, CHILD_GOOD },
    { "system-call",        RunSystemCall, 0, CHILD_GOOD },
    { "empty-code-return",  RunBadReturn, 0, CHILD_GOOD },
    { "empty-stack-return", RunBadReturn, 1, CHILD_GOOD },
    { "absent-code-return", RunBadReturn, 2, CHILD_GOOD },
    { "absent-stack-return", RunBadReturn, 3, CHILD_GOOD },
    { "thread-context",     RunThreadContext, 0, CHILD_GOOD },
};

static void RunChild(ULONG Index)
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if (!Setup16()) TerminateProcess(GetCurrentProcess(), CHILD_NO_LDT);
    TerminateProcess(GetCurrentProcess(), Cases[Index].Run(Cases[Index].Argument) ? CHILD_GOOD : 3);
}

static void RunCase(const char *Program, ULONG Index)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char CommandLine[MAX_PATH + 64];
    DWORD ExitCode, Wait;

    sprintf(CommandLine, "\"%s\" Code16 child %lu", Program, Index);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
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
        skip("%s: no 16-bit segments\n", Cases[Index].Name);
    else if (ExitCode == CHILD_OTHER_STUB)
        skip("%s: the system call stub has another form\n", Cases[Index].Name);
    else
        ok(ExitCode == Cases[Index].ExitCode, "%s: exit code 0x%lx, expected 0x%lx\n",
           Cases[Index].Name, ExitCode, Cases[Index].ExitCode);
}

START_TEST(Code16)
{
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);
    BOOL Wow64 = FALSE;
    ULONG Index;

    if (IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64)
    {
        skip("A 64-bit system has no local descriptor table\n");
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
