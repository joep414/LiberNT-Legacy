/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A fault while an i386 trap exit loads user selectors is traced back to the frame of the user
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#define _GNU_SOURCE
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#define VOID void
#define FASTCALL
#define FAR
#define _In_
#define _Inout_
#define TRUE 1
#define FALSE 0
#define FIELD_OFFSET(Type, Field) ((ULONG)offsetof(Type, Field))
#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#define RtlMoveMemory memmove
#define UNREACHABLE __builtin_unreachable()
#define EFLAGS_V86_MASK 0x20000
#define KGDT_R0_CODE 0x08
#define RPL_MASK 3
#define TRAMPOLINE_TEB 0x13000
#define KI_IRET_FRAME_DISTANCE 0xC
#define KiUserTrap(Frame) (((Frame)->SegCs & 1) != 0)

typedef void *PVOID;
typedef uint8_t UCHAR, BOOLEAN;
typedef int8_t CHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef uint64_t ULONG64;
typedef uintptr_t ULONG_PTR;

#include "i386_trap_exit_frame.h"

typedef VOID (*PFAST_SYSTEM_CALL_EXIT)(PKTRAP_FRAME);
#include "i386_trap_exit_type.h"

typedef struct { PVOID Teb; } KTHREAD, *PKTHREAD;

static KTHREAD Thread;
static jmp_buf Left;
static PKTRAP_FRAME LeftWith;
static int Failures;

#define KeGetCurrentThread() (&Thread)
#define Ki386BiosCallReturnAddress 0x80123456

static VOID Leave(PKTRAP_FRAME Frame) { LeftWith = Frame; longjmp(Left, 1); }

static const KI_TRAP_EXIT KiTrapExits[4] =
{
    { 0x80001000, 0x80001010, 0x80001018, Leave },
    { 0x80002000, 0x80002004, 0x80002007, Leave },
    { 0x80003000, 0x80003004, 0, Leave },
    { 0x80004000, 0x80004010, 0x8000401F, Leave },
};

typedef struct { ULONG Base; } KGDTENTRY, *PKGDTENTRY;
typedef struct { PVOID GDT; } KIPCR, *PKIPCR;

static KGDTENTRY Gdt[0x100 / 8];
static KIPCR Pcr = { Gdt };

#define DECLSPEC_NORETURN
#define DECLSPEC_NOINLINE
#define KI_LDT_STACK_OFFSET 0x8000
#define KGDT_LDT_STACK 0x60
#define KeGetPcr() (&Pcr)
#define KiGetGdtEntry(Table, Selector) ((PKGDTENTRY)(Table) + (Selector) / 8)
#define KiSetGdtDescriptorBase(Entry, Value) ((Entry)->Base = (Value))
#define KiTrapReturnLdtStack Leave

#include "i386_trap_exit_code.h"

#define CHECK(Condition) do { if (!(Condition)) { printf("%s: %s\n", Name, #Condition); Failures++; } } while (0)

static UCHAR *Stack;

static PKTRAP_FRAME MakeUserFrame(void)
{
    PKTRAP_FRAME Frame = (PKTRAP_FRAME)(Stack + 0x800);

    memset(Stack, 0xEE, 0x1000);
    Frame->SegDs = 0x0F;
    Frame->SegEs = 0x17;
    Frame->SegGs = 0x1F;
    Frame->SegFs = 0x3B;
    Frame->Eip = 0x401000;
    Frame->SegCs = 0x27;
    Frame->EFlags = 0x202;
    Frame->HardwareEsp = 0x12F000;
    Frame->HardwareSegSs = 0x23;
    return Frame;
}

static PKTRAP_FRAME Recover(PKTRAP_FRAME Fault)
{
    LeftWith = NULL;
    if (setjmp(Left)) return NULL;
    return KiRecoverTrapExit(Fault);
}

static void CheckSegments(const char *Name, ULONG Eip, ULONG ErrorCode, ULONG Ds, ULONG Es, ULONG Fs, ULONG Gs)
{
    PKTRAP_FRAME User = MakeUserFrame(), Fault = (PKTRAP_FRAME)(Stack + 0x200);

    Fault->SegCs = KGDT_R0_CODE;
    Fault->EFlags = 2;
    Fault->Eip = Eip;
    Fault->Ecx = (ULONG)(ULONG_PTR)User;
    Fault->ErrCode = ErrorCode;
    CHECK(Recover(Fault) == NULL && LeftWith == User);
    CHECK(User->SegDs == Ds && User->SegEs == Es && User->SegFs == Fs && User->SegGs == Gs);
    CHECK(User->Eip == 0x401000 && User->SegCs == 0x27);
}

static PKTRAP_FRAME MakeIretFault(PKTRAP_FRAME User, ULONG Eip)
{
    PKTRAP_FRAME Fault = (PKTRAP_FRAME)((UCHAR *)User - 0xC);

    memset(Fault, 0x55, offsetof(KTRAP_FRAME, ErrCode));
    Fault->Eax = 0x11111111;
    Fault->Ebp = 0x77777777;
    Fault->Esi = 0x33333333;
    Fault->SegDs = 0x0F;
    Fault->ErrCode = 0x24;
    Fault->Eip = Eip;
    Fault->SegCs = KGDT_R0_CODE;
    Fault->EFlags = 2;
    return Fault;
}

static void CheckLdtStack(const char *Name, ULONG Esp)
{
    PKTRAP_FRAME User = MakeUserFrame();
    ULONG Offset, Base;

    User->HardwareEsp = Esp;
    User->HardwareSegSs = 0x17;
    memset(Gdt, 0, sizeof(Gdt));
    LeftWith = NULL;
    if (!setjmp(Left)) KiReturnToLdtStack(User);

    Offset = User->DbgArgMark;
    Base = Gdt[KGDT_LDT_STACK / 8].Base;
    CHECK(LeftWith == User && User->DbgArgPointer == KGDT_LDT_STACK);
    CHECK(Base + Offset == (ULONG)(ULONG_PTR)&User->Eip);
    CHECK(Offset >> 16 == Esp >> 16);
    CHECK((Offset & 0xFFFF) >= 0x400 && (Offset & 0xFFFF) + 5 * sizeof(ULONG) <= 0x10000);
    CHECK(User->HardwareEsp == Esp && User->HardwareSegSs == 0x17);
}

int main(void)
{
    const char *Name;
    PKTRAP_FRAME User, Fault;
    KTRAP_FRAME Before;

    Stack = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (Stack == MAP_FAILED) return 2;

    CheckSegments("ds", 0x80001000, 0x0C, 0, 0x17, 0x3B, 0x1F);
    CheckSegments("es", 0x80001004, 0x14, 0x0F, 0, 0x3B, 0x1F);
    CheckSegments("fs in a system call", 0x80003000, 0x38, 0x0F, 0x17, 0, 0x1F);
    CheckSegments("external event", 0x80001004, 0x15, 0x0F, 0, 0x3B, 0x1F);
    CheckSegments("no match", 0x80001004, 0x44, 0, 0, 0, 0);
    CheckSegments("error code 0", 0x80001004, 0, 0, 0, 0, 0);

    Name = "return";
    User = MakeUserFrame();
    Fault = MakeIretFault(User, 0x80001018);
    CHECK(Recover(Fault) == User);
    CHECK(User->Eax == 0x11111111 && User->Ebp == 0x77777777 && User->Esi == 0x33333333 && User->SegDs == 0x0F);
    CHECK(User->ErrCode == 0x24);
    CHECK(User->Eip == 0x401000 && User->SegCs == 0x27 && User->EFlags == 0x202);
    CHECK(User->HardwareEsp == 0x12F000 && User->HardwareSegSs == 0x23);

    CheckSegments("ds with a 16-bit stack", 0x80004000, 0x0C, 0, 0x17, 0x3B, 0x1F);

    Name = "return to a 16-bit stack that faults";
    User = MakeUserFrame();
    Fault = MakeIretFault(User, 0x8000401F);
    CHECK(Recover(Fault) == User);

    CheckLdtStack("low stack", 0x00000FF0);
    CheckLdtStack("upper half set", 0x1234F000);
    CheckLdtStack("upper half of the kernel", 0xDA12FFFE);
    CheckLdtStack("all bits", 0xFFFFFFFF);

    Name = "BIOS call return";
    Thread.Teb = (PVOID)TRAMPOLINE_TEB;
    User = MakeUserFrame();
    User->Eip = Ki386BiosCallReturnAddress;
    User->SegCs = KGDT_R0_CODE | RPL_MASK;
    Fault = MakeIretFault(User, 0x80001018);
    CHECK(Recover(Fault) == Fault);
    CHECK(Fault->HardwareEsp == Ki386BiosCallReturnAddress && Fault->HardwareSegSs == (KGDT_R0_CODE | RPL_MASK));

    Name = "BIOS call return address from a program";
    Thread.Teb = (PVOID)0x7FFDE000;
    User = MakeUserFrame();
    User->Eip = Ki386BiosCallReturnAddress;
    User->SegCs = KGDT_R0_CODE | RPL_MASK;
    Fault = MakeIretFault(User, 0x80001018);
    CHECK(Recover(Fault) == User);

    Name = "fault elsewhere";
    Fault = MakeIretFault(MakeUserFrame(), 0x80001010);
    Before = *Fault;
    CHECK(Recover(Fault) == Fault && !memcmp(&Before, Fault, sizeof(Before)));

    Name = "user fault";
    Fault = MakeUserFrame();
    Fault->Eip = 0x80001000;
    CHECK(Recover(Fault) == Fault);
    return Failures != 0;
}
