/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Processors whose PAT cannot override an uncached MTRR get a write-combining range for device memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include <debug.h>
#include <hostrt.h>
#include "x86_memory_type_model.h"
#include "i386_memory_type_state.h"

static BOOLEAN ModelDisable(VOID) { BOOLEAN Old = ModelInterrupts; ModelInterrupts = FALSE; return Old; }
#define KeDisableInterrupts ModelDisable
#define KeRestoreInterrupts(Enable) ((void)(ModelInterrupts = (Enable)))

static ULONG ModelVendor, ModelExtended, ModelPhysicalBits;
ULONG KeI386CpuType, KeI386CpuStep;

ULONG NTAPI KiGetCpuVendor(VOID) { return ModelVendor; }

VOID __cpuidex(int CpuInfo[4], int Function, int SubFunction)
{
    (void)SubFunction;
    memset(CpuInfo, 0, 4 * sizeof(int));
    if ((ULONG)Function == 0x80000000)
        CpuInfo[0] = (int)ModelExtended;
    else if ((ULONG)Function == 0x80000008 && ModelExtended >= 0x80000008)
        CpuInfo[0] = (int)ModelPhysicalBits;
}

ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Function, ULONG_PTR Argument)
{
    ModelBroadcasts++;
    ModelCacheClean = ModelTlbClean = FALSE;
    Function(Argument);
    ModelCheckRestored();
    return 0;
}

#include "ntos/ke/i386/mtrr.c"

#define MASK36(Size) ((0x1000000000ULL - (Size)) | 0x800)

static VOID Start(ULONG Vendor, ULONG Family, ULONG Model, ULONG64 Cap, ULONG64 DefType)
{
    ModelReset(Cap, DefType);
    ModelVendor = Vendor;
    ModelExtended = 0;
    KiWriteCombineSlots = 0;
    KeI386CpuType = Family;
    KeI386CpuStep = Model << 8;
    ModelVariable[0] = 0 | 6;
    ModelVariable[1] = MASK36(0x10000000ULL);
    KiInitializeMTRR(TRUE);
    HOST_CHECK_MSG(ModelTypeWrites == 0, "initialization changed a memory type");
}

static VOID Expect(PCSTR Name, ULONG Slot, ULONG64 Base, ULONG64 Size)
{
    HOST_CHECK_MSG(ModelVariable[2 * Slot] == (Base | 1) && ModelVariable[2 * Slot + 1] == MASK36(Size),
                   "%s: range %u is %#llx mask %#llx, expected %#llx size %#llx", Name, Slot,
                   (unsigned long long)ModelVariable[2 * Slot], (unsigned long long)ModelVariable[2 * Slot + 1],
                   (unsigned long long)Base, (unsigned long long)Size);
    HOST_CHECK_MSG(ModelDefType == 0xC00, "%s: default type %#llx", Name, (unsigned long long)ModelDefType);
}

static VOID ExpectUsed(PCSTR Name, ULONG Used)
{
    ULONG Slot, Count = 0;

    for (Slot = 0; Slot < 8; Slot++)
        Count += (ModelVariable[2 * Slot + 1] & 0x800) != 0;
    HOST_CHECK_MSG(Count == Used, "%s: %u ranges in use, expected %u", Name, Count, Used);
    HOST_CHECK_MSG(ModelVariable[0] == 6 && ModelVariable[1] == MASK36(0x10000000ULL), "%s: the firmware range changed", Name);
}

static VOID Refused(PCSTR Name, ULONG64 Base, ULONG64 Bytes)
{
    ULONG Before = ModelTypeWrites;

    KiSetWriteCombineRange(Base, Bytes);
    HOST_CHECK_MSG(ModelTypeWrites == Before, "%s: a memory type was changed", Name);
}

int main(void)
{
    ULONG Slot;

    Start(CPU_INTEL, 6, 7, 0x508, 0xC00);
    KiSetWriteCombineRange(0xE0000000ULL, 0x800000);
    Expect("frame buffer", 1, 0xE0000000ULL, 0x800000);
    ExpectUsed("frame buffer", 2);
    Refused("same range again", 0xE0000000ULL, 0x800000);
    Refused("part of the range", 0xE0400000ULL, 0x1000);
    KiSetWriteCombineRange(0xE0000000ULL, 0x1000000);
    Expect("larger range over a write-combining one", 2, 0xE0000000ULL, 0x1000000);

    Start(CPU_INTEL, 6, 7, 0x508, 0xC00);
    KiSetWriteCombineRange(0xE0000000ULL, 0x300000);
    Expect("3 MB", 1, 0xE0000000ULL, 0x200000);
    Expect("3 MB", 2, 0xE0200000ULL, 0x100000);
    ExpectUsed("3 MB", 3);

    Start(CPU_INTEL, 6, 7, 0x508, 0xC00);
    KiSetWriteCombineRange(0xE0000010ULL, 0x3FFFE0);
    Expect("partial pages", 1, 0xE0000000ULL, 0x400000);
    ExpectUsed("partial pages", 2);

    Start(CPU_INTEL, 6, 7, 0x508, 0xC00);
    KiSetWriteCombineRange(0xE0001000ULL, 0x7FF000);
    ExpectUsed("small leading pieces are left out", 4);
    for (Slot = 1; Slot < 4; Slot++)
        HOST_CHECK(ModelVariable[2 * Slot] >= 0xE0100000ULL && ModelVariable[2 * Slot] < 0xE0800000ULL);

    Start(CPU_INTEL, 6, 7, 0x508, 0xC00);
    for (Slot = 1; Slot < 8; Slot++)
        KiSetWriteCombineRange(0xE0000000ULL + Slot * 0x1000000ULL, 0x400000);
    ExpectUsed("all ranges", 8);
    Refused("no free range", 0xF0000000ULL, 0x400000);

    Start(CPU_INTEL, 6, 7, 0x508, 0xC00);
    ModelVariable[2] = 0xE0000000ULL;
    ModelVariable[3] = MASK36(0x1000000ULL);
    Refused("range the firmware made uncached", 0xE0000000ULL, 0x400000);
    Refused("range that contains an uncached one", 0xE0000000ULL, 0x2000000);
    Refused("RAM", 0x00800000ULL, 0x400000);
    Refused("first megabyte", 0xA0000ULL, 0x20000);
    Refused("empty", 0xE8000000ULL, 0);
    Refused("wraps", ~0ULL - 0xFFF, 0x4000);
    Refused("above the physical address limit", 0x1000000000ULL, 0x400000);

    Start(CPU_INTEL, 6, 13, 0x508, 0xC00);
    ModelExtended = 0x80000008;
    ModelPhysicalBits = 32;
    KiInitializeMTRR(TRUE);
    KiSetWriteCombineRange(0xE0000000ULL, 0x400000);
    HOST_CHECK_MSG(ModelVariable[3] == 0xFFC00800ULL, "32 address bits: mask %#llx", (unsigned long long)ModelVariable[3]);

    Start(CPU_INTEL, 6, 7, 0x508, 0x406);
    Refused("MTRRs off", 0xE0000000ULL, 0x400000);
    Start(CPU_INTEL, 6, 7, 0x508, 0xC06);
    Refused("write-back default type", 0xE0000000ULL, 0x400000);
    Start(CPU_INTEL, 6, 7, 0x108, 0xC00);
    Refused("no write-combining support", 0xE0000000ULL, 0x400000);
    Start(CPU_INTEL, 6, 15, 0x508, 0xC00);
    Refused("newer processor", 0xE0000000ULL, 0x400000);
    Start(CPU_INTEL, 5, 9, 0x508, 0xC00);
    Refused("family 5", 0xE0000000ULL, 0x400000);
    Start(CPU_AMD, 6, 7, 0x508, 0xC00);
    Refused("another vendor", 0xE0000000ULL, 0x400000);

    return HOST_CHECK_DONE();
}
