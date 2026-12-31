/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An i386 address space switch loads the descriptor table of the new process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define NTAPI
#define FASTCALL
#define _In_
#define ASSERT(Condition) ((void)0)
#define DPRINT(...) ((void)0)
#define UNREFERENCED_PARAMETER(P) ((void)(P))
#define KGDT_LDT 0x48
#define EFLAGS_INTERRUPT_MASK 0x200
#define KPROCESS_DTB0(Process) ((Process)->DirectoryTableBase)

typedef uint8_t UCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef uint64_t ULONGLONG, *PULONGLONG;
typedef int32_t LONG, *PLONG;

#include "i386_ldt_switch_gdt.h"

typedef struct _KPROCESS
{
    KGDTENTRY LdtDescriptor;
    ULONG DirectoryTableBase;
    USHORT IopmOffset;
    LONG ActiveProcessors;
} KPROCESS, *PKPROCESS;

typedef struct { USHORT IoMapBase; } KTSS;
typedef struct { ULONG SetMember; PKGDTENTRY GDT; KTSS *TSS; } KIPCR, *PKIPCR;

static KGDTENTRY TestGdt[32];
static KTSS TestTss;
static KIPCR TestPcr = { 1, TestGdt, &TestTss };
static KGDTENTRY LoadedLdt;
static ULONG Interrupts = EFLAGS_INTERRUPT_MASK;
static int Loads;
static int LoadsWithInterrupts;
static int Failures;

#define KeGetPcr() (&TestPcr)
#define KiProcessActiveProcessors(Process) (&(Process)->ActiveProcessors)

static LONG InterlockedXor(PLONG Target, LONG Value) { LONG Old = *Target; *Target ^= Value; return Old; }
static void __writecr3(ULONG Value) { (void)Value; }
static void Ke386SetGs(USHORT Value) { (void)Value; }
static ULONG __readeflags(void) { return Interrupts; }
static void _disable(void) { Interrupts = 0; }
static void _enable(void) { Interrupts = EFLAGS_INTERRUPT_MASK; }

static void KeSetGdtSelector(ULONG Entry, ULONG Value1, ULONG Value2)
{
    ULONG Value[2] = { Value1, Value2 };

    memcpy(&TestGdt[Entry / sizeof(KGDTENTRY)], Value, sizeof(Value));
}

static void Ke386SetLocalDescriptorTable(USHORT Selector)
{
    Loads++;
    if (Interrupts) LoadsWithInterrupts++;
    if (Selector)
        LoadedLdt = TestGdt[Selector / sizeof(KGDTENTRY)];
    else
        memset(&LoadedLdt, 0, sizeof(LoadedLdt));
}

#include "i386_ldt_switch_load.h"
#include "i386_ldt_switch_swap.h"

static KPROCESS MakeProcess(ULONG Base, USHORT Limit)
{
    KPROCESS Process;

    memset(&Process, 0, sizeof(Process));
    if (Limit)
    {
        Process.LdtDescriptor.LimitLow = Limit;
        Process.LdtDescriptor.BaseLow = (USHORT)Base;
        Process.LdtDescriptor.HighWord.Bytes.BaseMid = (UCHAR)(Base >> 16);
        Process.LdtDescriptor.HighWord.Bytes.Flags1 = 0x82;
        Process.LdtDescriptor.HighWord.Bytes.BaseHi = (UCHAR)(Base >> 24);
    }
    return Process;
}

static void CheckSwitch(const char *Name, KPROCESS Old, KPROCESS New, int ExpectedLoads)
{
    LoadedLdt = Old.LdtDescriptor;
    Loads = LoadsWithInterrupts = 0;
    KiSwapProcess(&New, &Old);

    if (memcmp(&LoadedLdt, &New.LdtDescriptor, sizeof(LoadedLdt)))
    {
        printf("%s: the table of the new process is not loaded\n", Name);
        Failures++;
    }
    if (Loads != ExpectedLoads)
    {
        printf("%s: %d loads, expected %d\n", Name, Loads, ExpectedLoads);
        Failures++;
    }
    if (LoadsWithInterrupts)
    {
        printf("%s: loaded with interrupts on\n", Name);
        Failures++;
    }
    if (!Interrupts)
    {
        printf("%s: interrupts stay off\n", Name);
        Failures++;
        _enable();
    }
}

int main(void)
{
    CheckSwitch("same size", MakeProcess(0x81234000, 0xFFF), MakeProcess(0x82345000, 0xFFF), 1);
    CheckSwitch("other size", MakeProcess(0x81234000, 0xFFF), MakeProcess(0x82345000, 0x1FFF), 1);
    CheckSwitch("to none", MakeProcess(0x81234000, 0xFFF), MakeProcess(0, 0), 1);
    CheckSwitch("from none", MakeProcess(0, 0), MakeProcess(0x82345000, 0xFFF), 1);
    CheckSwitch("both none", MakeProcess(0, 0), MakeProcess(0, 0), 0);
    return Failures != 0;
}
