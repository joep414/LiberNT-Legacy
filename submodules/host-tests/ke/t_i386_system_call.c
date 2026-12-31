/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     i386 system calls with bad argument pointers fail, and no kernel address reaches the registers of the user
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stddef.h>
#include <stdint.h>

#define VOID void
#define NTAPI __attribute__((stdcall))
#define FASTCALL
#define FORCEINLINE static inline
#define _Out_
#define UNREFERENCED_PARAMETER(Parameter) ((void)(Parameter))
#define FAR
#define _In_
#define _In_opt_
#define _Inout_
#define DECLSPEC_NORETURN __attribute__((noreturn))
#define TRUE 1
#define FALSE 0
#define ASSERT(Condition) do { if (!(Condition)) Fail("assert " #Condition); } while (0)
#define UNIMPLEMENTED_FATAL() Fail("unimplemented")
#define UNREACHABLE __builtin_unreachable()

typedef void *PVOID;
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN;
typedef char CHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;

#include "i386_trap_exit_frame.h"

#define SIZE_OF_80387_REGISTERS 80
#define SIZE_OF_FX_REGISTERS 128
#define MAXIMUM_SUPPORTED_EXTENSION 512
#include "i386_system_call_context_type.h"
#include "i386_system_call_fx_type.h"

typedef CONTEXT *PCONTEXT;
typedef struct _KEXCEPTION_FRAME *PKEXCEPTION_FRAME;
typedef UCHAR KIRQL;
typedef CHAR KPROCESSOR_MODE;

#define CONTEXT_CONTROL 0x10001
#define CONTEXT_INTEGER 0x10002
#define CONTEXT_SEGMENTS 0x10004
#define CONTEXT_FLOATING_POINT 0x10008
#define CONTEXT_DEBUG_REGISTERS 0x10010
#define CONTEXT_EXTENDED_REGISTERS 0x10020
#define FRAME_EDITED 0xFFF8
#define KGDT_R0_CODE 0x08
#define KGDT_R0_DATA 0x10
#define KGDT_R3_CODE 0x18
#define KGDT_R3_DATA 0x20
#define KGDT_R0_PCR 0x30
#define RPL_MASK 3
#define DR_MASK(x) (1 << (x))
#define DR_REG_MASK 0x4F
#define DR6_LEGAL 0xE00F
#define DR7_LEGAL 0xFFFF0155
#define DR7_OVERRIDE_V 0x04
#define DR7_RESERVED_MASK 0xDC00
#define DR7_OVERRIDE_MASK 0xF0000
#define CR0_MP 2
#define CR0_EM 4
#define CR0_TS 8
#define EFLAGS_IOPL 0x3000
#define APC_LEVEL 1
#define EXCEPTION_CHAIN_END ((PVOID)~0U)

#define EFLAGS_V86_MASK 0x20000
#define SERVICE_TABLE_SHIFT 8
#define SERVICE_TABLE_MASK 0x10
#define SERVICE_TABLE_TEST 0x10
#define SERVICE_NUMBER_MASK 0xFFF
#define PASSIVE_LEVEL 0
#define KernelMode 0
#define UserMode 1
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
#define STATUS_INVALID_SYSTEM_SERVICE ((NTSTATUS)0xC000001C)
#define KiUserTrap(Frame) (((Frame)->SegCs & 1) != 0)
#define MI_IS_WRITE_ACCESS(ErrorCode) (((ErrorCode) & 2) != 0)

typedef struct _KTHREAD
{
    PKTRAP_FRAME TrapFrame;
    PVOID ServiceTable;
    PVOID FirstArgument;
    ULONG SystemCallNumber;
    CHAR PreviousMode;
    BOOLEAN GuiThread;
    BOOLEAN Iopl;
    struct { BOOLEAN ActiveDR7; } Header;
} KTHREAD, *PKTHREAD;
typedef struct { PULONG_PTR Base; PULONG Count; ULONG Limit; PUCHAR Number; } KSERVICE_TABLE_DESCRIPTOR, *PKSERVICE_TABLE_DESCRIPTOR;
typedef struct { ULONG KeSystemCalls; } KPRCB;
typedef struct { struct { ULONG DisallowWin32kSystemCalls; } MitigationFlagsValues; PVOID VdmObjects; } EPROCESS;
typedef struct { struct { PVOID ExceptionList; } NtTib; } KPCR;
typedef struct { ULONG GdiBatchCount; } TEB;

static KTHREAD CurrentThread;
static KPRCB Prcb;
static EPROCESS Process;
static TEB Teb;
static KPCR Pcr;
static ULONG_PTR MmHighestUserAddress = 0x7FFEFFFF;
static BOOLEAN KeI386FxsrPresent;
static ULONG KiMXCsrMask;
static ULONG_PTR MmUserProbeAddress = 0x7FFF0000;

#define KeGetCurrentThread() (&CurrentThread)
#define KeGetPreviousMode() (CurrentThread.PreviousMode)
#define KeGetCurrentPrcb() (&Prcb)
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define KeRaiseIrql(New, Old) ((void)(New))
#define KeLowerIrql(Irql) ((void)(Irql))
#define KeGetPcr() (&Pcr)
#define KeBugCheckEx(...) Fail("bugcheck")
#define KiFillTrapFrameDebug(Frame) ((Frame)->PreviousPreviousMode = (ULONG)-1)
#define KiHandleDebugRegistersOnTrapEntry(Frame) Fail("debug registers")
#define KiFlushNPXState(Area) Fail("floating point")
#define KiTagWordFnsaveToFxsave(Tag) (Tag)
#define Ke386SanitizeFlags(Flags, Mode) (Flags)
#define Ke386SanitizeSeg(Selector, Mode) (Selector)
#define Ki386AdjustEsp0(Frame)
#define KiGetGuiServiceFailureStatus(Number) STATUS_INVALID_SYSTEM_SERVICE
#define RtlCopyMemory memcpy
#define RtlZeroMemory(Buffer, Size) memset(Buffer, 0, Size)
#define _enable()
#define PsGetCurrentProcess() (&Process)
#define NtCurrentTeb() (&Teb)
#define KeGdiFlushUserBatch()
#define KiConvertToGuiThread(Frame, Arguments) Fail("conversion")
#define KiDbgPreServiceHook(Number, Arguments)
#define KiDbgPostServiceHook(Number, Status) (Status)
#define KiExitSystemCallDebugChecks(Id, Frame)

static long Linux(long Number, long A, long B, long C, long D, long E, long F)
{
    long Result;

    __asm__ volatile("pushl %%ebp\n\tpushl %7\n\tpopl %%ebp\n\tint $0x80\n\tpopl %%ebp"
                     : "=a"(Result) : "0"(Number), "b"(A), "c"(B), "d"(C), "S"(D), "D"(E), "m"(F) : "memory", "cc");
    return Result;
}

static DECLSPEC_NORETURN void Exit(int Code)
{
    for (;;) Linux(1, Code, 0, 0, 0, 0, 0);
}

static void Print(const char *Text)
{
    long Length = 0;

    while (Text[Length]) Length++;
    Linux(4, 1, (long)Text, Length, 0, 0, 0);
}

static DECLSPEC_NORETURN void Fail(const char *Text)
{
    Print(Text);
    Print("\n");
    Exit(2);
}

void *memset(void *Buffer, int Value, size_t Size)
{
    for (volatile UCHAR *Next = Buffer; Size; Size--) *Next++ = (UCHAR)Value;
    return Buffer;
}

void *memcpy(void *Target, const void *Source, size_t Size)
{
    for (size_t i = 0; i < Size; i++) ((volatile UCHAR *)Target)[i] = ((const UCHAR *)Source)[i];
    return Target;
}

static void *SehTarget[5], *ExitTarget[5];
static volatile int SehActive, Fatal;
static volatile NTSTATUS ExitStatus;

#define _SEH2_TRY if (!__builtin_setjmp(SehTarget)) { SehActive = 1;
#define _SEH2_EXCEPT(Filter) SehActive = 0; } else { SehActive = 0;
#define _SEH2_END }

extern CHAR KiSystemCallCopyArguments[] __asm__("_KiSystemCallCopyArguments");
extern CHAR KiSystemCallCopyFault[] __asm__("_KiSystemCallCopyFault");
NTSTATUS NTAPI KiSystemCallTrampoline(PVOID Handler, PVOID Arguments, ULONG StackBytes) __asm__("_KiSystemCallTrampoline");

static DECLSPEC_NORETURN void KiServiceExit(PKTRAP_FRAME Frame, NTSTATUS Status)
{
    ExitStatus = Status;
    __builtin_longjmp(ExitTarget, 1);
}

static VOID KiSystemServiceDispatch(PKTRAP_FRAME TrapFrame, PVOID Arguments);
#include "i386_system_call_link.h"
#include "i386_system_call_code.h"
#include "i386_system_call_context.h"

typedef struct
{
    ULONG Gs, Fs, Es, Ds, Edi, Esi, Ebp, Esp, Ebx, Edx, Ecx, Eax, Trap, Error, Eip, Cs, EFlags, UserEsp, Ss;
} SIGNAL_REGISTERS;

static void OnFault(int Signal, void *Info, ULONG *Context)
{
    SIGNAL_REGISTERS *Registers = (SIGNAL_REGISTERS *)(Context + 5);
    KTRAP_FRAME Frame;

    if (SehActive) __builtin_longjmp(SehTarget, 1);

    memset(&Frame, 0, sizeof(Frame));
    Frame.SegCs = 8;
    Frame.EFlags = Registers->EFlags;
    Frame.Eip = Registers->Eip;
    Frame.Eax = Registers->Eax;
    Frame.ErrCode = Registers->Error;
    if (KiRecoverSystemCallCopy(&Frame))
    {
        Registers->Eip = Frame.Eip;
        Registers->Eax = Frame.Eax;
        return;
    }
    Fatal = 1;
    __builtin_longjmp(ExitTarget, 1);
}

__asm__(".globl Restorer\nRestorer:\n\tmovl $173, %eax\n\tint $0x80\n");
extern char Restorer[];

static void CatchFaults(void)
{
    struct { void *Handler; ULONG Flags; void *Restorer; ULONG Mask[2]; }
        Action = { OnFault, 0x44000004, Restorer, { 0, 0 } };

    if (Linux(174, 11, (long)&Action, 0, 8, 0, 0) || Linux(174, 7, (long)&Action, 0, 8, 0, 0)) Fail("sigaction");
}

static ULONG *Map(ULONG Address, ULONG Size)
{
    if ((ULONG)Linux(192, Address, Size, 3, 0x100032, -1, 0) != Address) Fail("mmap");
    return (ULONG *)Address;
}

static int Failures;
static const char *Name;
static volatile ULONG Calls, Seen[4];

#define CHECK(Condition) do { if (!(Condition)) { Print(Name); Print(": " #Condition "\n"); Failures++; } } while (0)

static NTSTATUS NTAPI NoArguments(void) { Calls++; return 0x111; }
static NTSTATUS NTAPI FourArguments(ULONG A, ULONG B, ULONG C, ULONG D)
{
    Calls++;
    Seen[0] = A; Seen[1] = B; Seen[2] = C; Seen[3] = D;
    return 0x222;
}


static CONTEXT Read;

static void ReadRegisters(void)
{
    memset(&Read, 0xEE, sizeof(Read));
    Read.ContextFlags = CONTEXT_INTEGER;
    KeTrapFrameToContext(CurrentThread.TrapFrame, NULL, &Read);
}

static void WriteRegisters(void)
{
    CONTEXT Context;

    memset(&Context, 0, sizeof(Context));
    Context.Ecx = 0x41414141;
    Context.Edx = 0x42424242;
    KeContextToTrapFrame(&Context, NULL, CurrentThread.TrapFrame, CONTEXT_INTEGER, UserMode);
}

static NTSTATUS NTAPI GetContext(void) { ReadRegisters(); return 0x333; }
static NTSTATUS NTAPI SetContext(void) { WriteRegisters(); ReadRegisters(); return 0x444; }
static NTSTATUS NTAPI Continue(void)
{
    WriteRegisters();
    KiLeaveServiceException(&CurrentThread, CurrentThread.TrapFrame);
    ExitStatus = 0x555;
    __builtin_longjmp(ExitTarget, 1);
}
static NTSTATUS NTAPI FailConversion(void) { KiGuiConversionFailure(CurrentThread.TrapFrame); }

static ULONG_PTR Base[] = { (ULONG_PTR)NoArguments, (ULONG_PTR)FourArguments, (ULONG_PTR)GetContext,
                            (ULONG_PTR)SetContext, (ULONG_PTR)Continue, (ULONG_PTR)FailConversion };
static UCHAR Number[] = { 0, 16, 0, 0, 0, 0 };
static KSERVICE_TABLE_DESCRIPTOR Table = { Base, NULL, 6, Number };
static KTRAP_FRAME Outer;

static void Call(const char *Case, ULONG Service, ULONG Cs, ULONG Arguments)
{
    static KTRAP_FRAME Frame;

    Name = Case;
    memset(&Frame, 0xEE, sizeof(Frame));
    Frame.Eax = Service;
    Frame.SegCs = Cs;
    Frame.EFlags = 0x202;
    CurrentThread.TrapFrame = &Outer;
    CurrentThread.ServiceTable = &Table;
    CurrentThread.PreviousMode = (Cs & 1) ? UserMode : KernelMode;
    Calls = 0;
    Fatal = 0;
    ExitStatus = -1;
    if (!__builtin_setjmp(ExitTarget)) KiSystemServiceHandler(&Frame, (PVOID)Arguments);
}

static void TestContext(void)
{
    Call("registers read in a system call", 2, 0x1B, 0x20000000);
    CHECK(!Fatal && ExitStatus == 0x333 && CurrentThread.TrapFrame == &Outer);
    CHECK(Read.Eax == 2);
    CHECK(Read.Ecx == 0);
    CHECK(Read.Edx == 0);
    Call("registers set in a system call", 3, 0x1B, 0x20000000);
    CHECK(!Fatal && ExitStatus == 0x444);
    CHECK(Read.Ecx == 0x41414141 && Read.Edx == 0x42424242);
    CHECK(CurrentThread.TrapFrame == &Outer);
    Call("continue", 4, 0x1B, 0x20000000);
    CHECK(!Fatal && ExitStatus == 0x555);
    CHECK(CurrentThread.TrapFrame == &Outer);
    Call("failed conversion", 5, 0x1B, 0x20000000);
    CHECK(!Fatal && ExitStatus == STATUS_INVALID_SYSTEM_SERVICE && CurrentThread.TrapFrame == &Outer);
}

static void TestArguments(void)
{
    ULONG *Page = Map(0x20000000, 0x1000), *Kernel = Map(0x90000000, 0x1000), *Last = Map(0x7FFEF000, 0x1000), i;

    for (i = 0; i < 1024; i++) Page[i] = Kernel[i] = Last[i] = i + 1;

    Call("valid", 1, 0x1B, 0x20000000);
    CHECK(!Fatal && Calls == 1 && ExitStatus == 0x222 && CurrentThread.TrapFrame == &Outer);
    CHECK(Seen[0] == 1 && Seen[1] == 2 && Seen[2] == 3 && Seen[3] == 4);
    Call("last arguments of a page", 1, 0x1B, 0x20000FF0);
    CHECK(!Fatal && Calls == 1 && Seen[3] == 1024);

    Call("not mapped", 1, 0x1B, 0x30000000);
    CHECK(!Fatal && Calls == 0 && ExitStatus == STATUS_ACCESS_VIOLATION && CurrentThread.TrapFrame == &Outer);
    Call("null", 1, 0x1B, 0);
    CHECK(!Fatal && Calls == 0 && ExitStatus == STATUS_ACCESS_VIOLATION);
    Call("second half not mapped", 1, 0x1B, 0x20000FF8);
    CHECK(!Fatal && Calls == 0 && ExitStatus == STATUS_ACCESS_VIOLATION);
    Call("across the end of user memory", 1, 0x1B, 0x7FFEFFF8);
    CHECK(!Fatal && Calls == 0 && ExitStatus == STATUS_ACCESS_VIOLATION);
    Call("kernel memory", 1, 0x1B, 0x90000000);
    CHECK(!Fatal && Calls == 0 && ExitStatus == STATUS_ACCESS_VIOLATION);
    Call("no arguments, pointer not mapped", 0, 0x1B, 0x30000000);
    CHECK(!Fatal && Calls == 1 && ExitStatus == 0x111);

    Call("after the failures", 1, 0x1B, 0x20000000);
    CHECK(!Fatal && Calls == 1 && ExitStatus == 0x222 && Seen[0] == 1);
    Call("kernel caller", 1, 8, 0x90000000);
    CHECK(!Fatal && Calls == 1 && ExitStatus == 0x222 && Seen[0] == 1);
}

ULONG CallCopyWithMarkers(PVOID Handler, ULONG Arguments, ULONG StackBytes);
ULONG KeptRegisters[5], StackBefore;
__asm__(
    ".globl CallCopyWithMarkers\n"
    "CallCopyWithMarkers:\n\t"
    "pushal\n\t"
    "movl 36(%esp), %eax\n\t"
    "movl 40(%esp), %ecx\n\t"
    "movl 44(%esp), %edx\n\t"
    "movl $0x11111111, %ebx\n\t"
    "movl $0x22222222, %esi\n\t"
    "movl $0x33333333, %edi\n\t"
    "movl $0x44444444, %ebp\n\t"
    "movl %esp, StackBefore\n\t"
    "pushl %edx\n\t"
    "pushl %ecx\n\t"
    "pushl %eax\n\t"
    "call _KiSystemCallTrampoline\n\t"
    "movl %ebx, KeptRegisters\n\t"
    "movl %esi, KeptRegisters+4\n\t"
    "movl %edi, KeptRegisters+8\n\t"
    "movl %ebp, KeptRegisters+12\n\t"
    "movl %esp, KeptRegisters+16\n\t"
    "movl StackBefore, %esp\n\t"
    "movl %eax, 28(%esp)\n\t"
    "popal\n\t"
    "ret\n");

static void TestRegisters(void)
{
    static const ULONG Pointers[2] = { 0x20000000, 0x20000FF8 };
    ULONG Result, i;

    for (i = 0; i < 2; i++)
    {
        Name = i ? "registers after a failed copy" : "registers after a call";
        CurrentThread.PreviousMode = UserMode;
        Fatal = 0;
        if (!__builtin_setjmp(ExitTarget))
        {
            Result = CallCopyWithMarkers(FourArguments, Pointers[i], 16);
            CHECK(Result == (i ? (ULONG)STATUS_ACCESS_VIOLATION : 0x222));
            CHECK(KeptRegisters[0] == 0x11111111 && KeptRegisters[1] == 0x22222222);
            CHECK(KeptRegisters[2] == 0x33333333 && KeptRegisters[3] == 0x44444444);
            CHECK(KeptRegisters[4] == StackBefore);
        }
        CHECK(!Fatal);
    }
}

static void TestRecovery(void)
{
    KTRAP_FRAME Frame;

    Name = "recovery";
    memset(&Frame, 0, sizeof(Frame));
    CurrentThread.PreviousMode = UserMode;
    Frame.SegCs = 8;
    Frame.Eip = (ULONG)KiSystemCallCopyArguments;
    CHECK(KiRecoverSystemCallCopy(&Frame));
    CHECK(Frame.Eip == (ULONG)KiSystemCallCopyFault && Frame.Eax == (ULONG)STATUS_ACCESS_VIOLATION);

    Frame.Eip = (ULONG)KiSystemCallCopyArguments + 2;
    CHECK(!KiRecoverSystemCallCopy(&Frame));
    Frame.Eip = (ULONG)KiSystemCallCopyArguments;
    Frame.ErrCode = 2;
    CHECK(!KiRecoverSystemCallCopy(&Frame));
    Frame.ErrCode = 0;
    Frame.SegCs = 0x1B;
    CHECK(!KiRecoverSystemCallCopy(&Frame));
    Frame.SegCs = 8;
    CurrentThread.PreviousMode = KernelMode;
    CHECK(!KiRecoverSystemCallCopy(&Frame));
    CHECK(Frame.Eip == (ULONG)KiSystemCallCopyArguments);
}

void LeaveThroughFrame(PKTRAP_FRAME Frame);
extern char Landing[];
ULONG LandedEax, LandedEbx, LandedEcx, LandedEdx, SavedEsp;
__asm__(
    ".globl LeaveThroughFrame\n"
    "LeaveThroughFrame:\n\t"
    "movl 4(%esp), %ecx\n\t"
    "pushal\n\t"
    "movl %esp, SavedEsp\n\t"
    "movl $0xDEADBEEF, %edx\n\t"
    "jmp _KiSystemCallTrapReturn\n"
    ".globl Landing\n"
    "Landing:\n\t"
    "movl %eax, LandedEax\n\t"
    "movl %ebx, LandedEbx\n\t"
    "movl %ecx, LandedEcx\n\t"
    "movl %edx, LandedEdx\n\t"
    "movl SavedEsp, %esp\n\t"
    "popal\n\t"
    "ret\n");

#define FRAME_OFFSETS(Check) \
    Check(EBX, Ebx) Check(ESI, Esi) Check(EDI, Edi) Check(EBP, Ebp) Check(EAX, Eax) Check(ECX, Ecx) Check(EDX, Edx) \
    Check(DS, SegDs) Check(ES, SegEs) Check(FS, SegFs) Check(GS, SegGs) Check(EIP, Eip) Check(EFLAGS, EFlags) \
    Check(ESP, HardwareEsp) Check(TEMPESP, TempEsp) Check(LDT_STACK, DbgArgMark)
#define DECLARE(Constant, Field) extern char KTRAP_FRAME_##Constant[];
FRAME_OFFSETS(DECLARE)

static void TestExit(void)
{
    KTRAP_FRAME Frame;
    USHORT Cs, Fs;

    Name = "frame offsets";
#define COMPARE(Constant, Field) CHECK((ULONG)KTRAP_FRAME_##Constant == offsetof(KTRAP_FRAME, Field));
    FRAME_OFFSETS(COMPARE)

    __asm__("movw %%cs, %0\n\tmovw %%fs, %1" : "=r"(Cs), "=r"(Fs));
    memset(&Frame, 0xEE, sizeof(Frame));
    Frame.Eax = 0x12345678;
    Frame.Ebx = 0x87654321;
    Frame.SegFs = Fs;
    Frame.SegCs = Cs;
    Frame.EFlags = 0x202;
    Frame.Eip = (ULONG)Landing;
    Frame.HardwareEsp = 0x0012F000;
    LeaveThroughFrame(&Frame);

    Name = "exit";
    CHECK(LandedEax == 0x12345678 && LandedEbx == 0x87654321);
    CHECK(LandedEcx == 0x0012F000);
    CHECK(LandedEdx == (ULONG)Landing);
}

__attribute__((force_align_arg_pointer)) void _start(void)
{
    CatchFaults();
    TestArguments();
    TestRegisters();
    TestContext();
    TestRecovery();
    TestExit();
    Exit(Failures != 0);
}
