/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel use of the i386 FPU keeps the registers of every thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VOID void
#define NTAPI
#define FASTCALL
#define DECLSPEC_NORETURN __attribute__((noreturn))
#define _In_
#define _Out_
#define ASSERT(Condition) do { if (!(Condition)) { printf("ASSERT %s\n", #Condition); Failures++; } } while (0)
#define UNIMPLEMENTED_FATAL() abort()
#define CR0_MP 0x2
#define CR0_EM 0x4
#define CR0_TS 0x8
#define NPX_STATE_NOT_LOADED 0xA
#define NPX_STATE_LOADED 0
#define DISPATCH_LEVEL 2
#define FXSAVE_ALIGN 15
#define TAG_FLOATING_POINT_CONTEXT 1
#define TAG_FLOATING_POINT_FX 2
#define NonPagedPool 0
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define INVALID_FLOATING_POINT_STATE 0xE7
#define TRAP_CAUSE_UNKNOWN 0x12
#define ALIGN_UP_POINTER_BY(P, A) ((PFX_SAVE_AREA)(((uintptr_t)(P) + (A) - 1) & ~(uintptr_t)((A) - 1)))

typedef uint8_t UCHAR, KIRQL;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR;
typedef int32_t NTSTATUS;
typedef void *PVOID;
typedef struct { PVOID Context; } KFLOATING_SAVE, *PKFLOATING_SAVE;
typedef struct { int Registers; ULONG NpxSavedCpu; ULONG Cr0NpxState; } FX_SAVE_AREA, *PFX_SAVE_AREA;
typedef struct { UCHAR NpxState; FX_SAVE_AREA Area; } KTHREAD, *PKTHREAD;
typedef struct { PKTHREAD CurrentThread, NpxThread; } KPRCB, *PKPRCB;
typedef struct { ULONG Eip; } KTRAP_FRAME, *PKTRAP_FRAME;

enum { INITIAL = 1, APPLICATION, OTHER, DRIVER };

static int Failures;
static KPRCB Prcb;
static ULONG Cr0Register;
static int Registers;
static int InterruptsOn = 1;
static int PoolAllocations, PoolLimit;
static jmp_buf TrapReturn;

#include "i386_floating_save_context.h"

#define KeGetCurrentPrcb() (&Prcb)
#define KeGetCurrentThread() (Prcb.CurrentThread)
#define KiGetThreadNpxArea(Thread) (&(Thread)->Area)
#define KeGetCurrentIrql() 0
#define KeI386NpxPresent 1
#define KiEnterTrap(TrapFrame) ((void)(TrapFrame))

static ULONG __readcr0(void) { return Cr0Register; }
static void __writecr0(ULONG Value) { Cr0Register = Value; }
static void _disable(void) { InterruptsOn = 0; }
static void _enable(void) { InterruptsOn = 1; }
static PVOID ExAllocatePoolWithTag(int Type, size_t Size, ULONG Tag)
{
    (void)Type; (void)Tag;
    if (PoolAllocations == PoolLimit) return NULL;
    PoolAllocations++;
    return malloc(Size);
}
static void ExFreePoolWithTag(PVOID Block, ULONG Tag) { (void)Tag; PoolAllocations--; free(Block); }
static DECLSPEC_NORETURN void KeBugCheckEx(ULONG Code, ULONG_PTR A, ULONG_PTR B, ULONG_PTR C, ULONG_PTR D)
{
    printf("bugcheck %x %lx %lx %lx %lx\n", Code, (long)A, (long)B, (long)C, (long)D);
    exit(1);
}
#define KeBugCheckWithTf(Code, A, B, C, D, Frame) KeBugCheckEx(Code, A, B, C, D)
static DECLSPEC_NORETURN void KiEoiHelper(PKTRAP_FRAME Frame) { (void)Frame; longjmp(TrapReturn, 1); }
static DECLSPEC_NORETURN void KiNpxHandler(PKTRAP_FRAME Frame, PKTHREAD Thread, PFX_SAVE_AREA Area)
{
    (void)Frame; (void)Thread; (void)Area;
    printf("unexpected FPU error\n");
    exit(1);
}

static void TouchFpu(void);
static void Ke386SaveFpuState(PFX_SAVE_AREA Area) { TouchFpu(); Area->Registers = Registers; }
static void Ke386LoadFpuState(PFX_SAVE_AREA Area) { TouchFpu(); Registers = Area->Registers; }
static void Ke386RestoreFpuState(PFX_SAVE_AREA Area) { TouchFpu(); Registers = Area->Registers; }
static void Ke386FnInit(void) { TouchFpu(); Registers = INITIAL; }
static void Ke386ClearFpExceptions(void) { TouchFpu(); }

#include "i386_floating_save_trap.h"
/* From the function name on: the attribute in front of it is for another compiler. */
NTSTATUS
#include "i386_floating_save_save.h"
NTSTATUS
#include "i386_floating_save_restore.h"

/* The processor raises the fault again until the handler has cleared the reason. */
static void TouchFpu(void)
{
    KTRAP_FRAME Frame = { 0 };
    int Flag = InterruptsOn;

    while (Cr0Register & (CR0_TS | CR0_EM))
    {
        if (!setjmp(TrapReturn)) KiTrap07Handler(&Frame);
        InterruptsOn = Flag;
    }
}

/* What KiSwapContextEntry does with the FPU. */
static void SwitchTo(PKTHREAD NewThread)
{
    if (Prcb.NpxThread)
    {
        if (Prcb.NpxThread->NpxState == NPX_STATE_LOADED)
        {
            Cr0Register = 0;
            Ke386SaveFpuState(&Prcb.NpxThread->Area);
            Prcb.NpxThread->NpxState = NPX_STATE_NOT_LOADED;
        }
        Prcb.NpxThread = NULL;
    }
    Prcb.CurrentThread = NewThread;
    Cr0Register = NewThread->NpxState | NewThread->Area.Cr0NpxState;
}

static void Expect(const char *Name, int Got, int Wanted)
{
    if (Got == Wanted) return;
    printf("%s: got %d, expected %d\n", Name, Got, Wanted);
    Failures++;
}

static KTHREAD Application, Other;

static void Begin(void)
{
    memset(&Prcb, 0, sizeof(Prcb));
    memset(&Application, 0, sizeof(Application));
    memset(&Other, 0, sizeof(Other));
    Application.NpxState = Other.NpxState = NPX_STATE_NOT_LOADED;
    Application.Area.Registers = Other.Area.Registers = INITIAL;
    PoolAllocations = 0;
    PoolLimit = 100;
    Registers = 0;
    SwitchTo(&Application);
    TouchFpu();
    Registers = APPLICATION;
}

static int UserRegisters(void)
{
    TouchFpu();
    return Registers;
}

static void KernelUse(const char *Name, int SwitchInside)
{
    KFLOATING_SAVE Save;

    Expect(Name, KeSaveFloatingPointState(&Save), STATUS_SUCCESS);
    Expect(Name, InterruptsOn, 1);
    TouchFpu();
    Expect(Name, Registers, INITIAL);
    Registers = DRIVER;
    if (SwitchInside)
    {
        SwitchTo(&Other);
        TouchFpu();
        Registers = OTHER;
        SwitchTo(&Application);
        TouchFpu();
        Expect(Name, Registers, DRIVER);
        if (SwitchInside == 2)
        {
            SwitchTo(&Other);
            TouchFpu();
            SwitchTo(&Application);
        }
    }
    Expect(Name, KeRestoreFloatingPointState(&Save), STATUS_SUCCESS);
    Expect(Name, InterruptsOn, 1);
    Expect(Name, UserRegisters(), APPLICATION);
    SwitchTo(&Other);
    SwitchTo(&Application);
    Expect(Name, UserRegisters(), APPLICATION);
    Expect(Name, PoolAllocations, 0);
}

int main(void)
{
    KFLOATING_SAVE Outer, Inner;

    Begin();
    KernelUse("registers loaded", 0);
    Begin();
    KernelUse("switch while the driver uses them", 1);
    Begin();
    KernelUse("switch before the restore", 2);

    /* The game was preempted after its last FPU instruction, another thread used the FPU, and the game
     * enters a driver that saves the state without the game having touched the FPU again. */
    Begin();
    SwitchTo(&Other);
    TouchFpu();
    Registers = OTHER;
    SwitchTo(&Application);
    KernelUse("switch before the save", 0);
    SwitchTo(&Other);
    Expect("the other thread", UserRegisters(), OTHER);

    /* A thread that never used the FPU gets the initial state, not the last user's. */
    Begin();
    SwitchTo(&Other);
    Expect("first use", KeSaveFloatingPointState(&Outer), STATUS_SUCCESS);
    Expect("first use", KeRestoreFloatingPointState(&Outer), STATUS_SUCCESS);
    Expect("first use", UserRegisters(), INITIAL);
    SwitchTo(&Application);
    Expect("first use, owner", UserRegisters(), APPLICATION);

    /* Nested use */
    Begin();
    SwitchTo(&Other);
    TouchFpu();
    Registers = OTHER;
    SwitchTo(&Application);
    KeSaveFloatingPointState(&Outer);
    TouchFpu();
    Registers = DRIVER;
    KeSaveFloatingPointState(&Inner);
    TouchFpu();
    Registers = OTHER;
    KeRestoreFloatingPointState(&Inner);
    Expect("nested, inner", UserRegisters(), DRIVER);
    KeRestoreFloatingPointState(&Outer);
    Expect("nested, outer", UserRegisters(), APPLICATION);

    /* No memory: nothing changes */
    Begin();
    for (PoolLimit = 0; PoolLimit < 2; PoolLimit++)
    {
        Expect("no memory", KeSaveFloatingPointState(&Outer), STATUS_INSUFFICIENT_RESOURCES);
        Expect("no memory", PoolAllocations, 0);
        Expect("no memory", UserRegisters(), APPLICATION);
    }

    if (!Failures) printf("ok\n");
    return Failures != 0;
}
