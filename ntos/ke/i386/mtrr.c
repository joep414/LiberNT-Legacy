/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     i386 memory type range register setup
 * COPYRIGHT:   Copyright Alex Ionescu <alex.ionescu@reactos.org>
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#define MSR_MTRR_CAP                0x00FE
#define MSR_MTRR_PHYS_BASE0         0x0200
#define MSR_MTRR_PHYS_MASK0         0x0201
#define MSR_MTRR_DEF_TYPE           0x02FF
#define MTRR_CAP_VARIABLE_COUNT     0x0FF
#define MTRR_CAP_WRITE_COMBINING    0x400
#define MTRR_DEF_TYPE_ENABLE        0x800
#define MTRR_TYPE_MASK              0x0FF
#define MTRR_MASK_VALID             0x800
#define MTRR_FIXED_RANGE_END        0x100000

typedef struct _KI_MTRR_RANGE
{
    ULONG Slot;
    ULONG64 Base;
    ULONG64 Mask;
} KI_MTRR_RANGE, *PKI_MTRR_RANGE;

static KSPIN_LOCK KiMtrrLock;
static ULONG KiWriteCombineSlots;
static ULONG64 KiMtrrAddressMask;

VOID
KiBeginMemoryTypeChange(
    _Out_ PKI_MEMORY_TYPE_CHANGE Change)
{
    Change->Interrupts = KeDisableInterrupts();
    Change->Cr0 = __readcr0();
    Change->Cr4 = __readcr4();

    __writecr0((Change->Cr0 | CR0_CD) & ~CR0_NW);
    __wbinvd();
    __writecr4(Change->Cr4 & ~CR4_PGE);
    __writecr3(__readcr3());
}

VOID
KiEndMemoryTypeChange(
    _In_ PKI_MEMORY_TYPE_CHANGE Change)
{
    ASSERT(__readcr0() & CR0_CD);
    ASSERT(!(__readcr4() & CR4_PGE));

    __wbinvd();
    __writecr3(__readcr3());
    __writecr0(Change->Cr0);
    __writecr4(Change->Cr4);
    KeRestoreInterrupts(Change->Interrupts);
}

static
ULONG_PTR
NTAPI
KiLoadMtrrRange(
    _In_ ULONG_PTR Context)
{
    PKI_MTRR_RANGE Range = (PKI_MTRR_RANGE)Context;
    KI_MEMORY_TYPE_CHANGE Change;
    ULONG64 DefaultType;

    ASSERT(Range->Slot < KiWriteCombineSlots);

    KiBeginMemoryTypeChange(&Change);
    DefaultType = __readmsr(MSR_MTRR_DEF_TYPE);
    __writemsr(MSR_MTRR_DEF_TYPE, DefaultType & ~(ULONG64)MTRR_DEF_TYPE_ENABLE);
    __writemsr(MSR_MTRR_PHYS_BASE0 + 2 * Range->Slot, Range->Base);
    __writemsr(MSR_MTRR_PHYS_MASK0 + 2 * Range->Slot, Range->Mask);
    __writemsr(MSR_MTRR_DEF_TYPE, DefaultType);
    KiEndMemoryTypeChange(&Change);
    return 0;
}

static
BOOLEAN
KiAddWriteCombineBlock(
    _In_ ULONG64 Base,
    _In_ ULONG64 Size)
{
    ULONG64 BlockMask = KiMtrrAddressMask & ~(Size - 1);
    ULONG Free = KiWriteCombineSlots;
    KI_MTRR_RANGE Range;
    ULONG Slot;

    ASSERT(Size >= PAGE_SIZE && (Size & (Size - 1)) == 0);
    ASSERT((Base & ~BlockMask) == 0);

    for (Slot = 0; Slot < KiWriteCombineSlots; Slot++)
    {
        ULONG64 SlotBase, SlotMask = __readmsr(MSR_MTRR_PHYS_MASK0 + 2 * Slot);

        if (!(SlotMask & MTRR_MASK_VALID))
        {
            if (Free == KiWriteCombineSlots)
                Free = Slot;
            continue;
        }

        SlotMask &= KiMtrrAddressMask;
        SlotBase = __readmsr(MSR_MTRR_PHYS_BASE0 + 2 * Slot);
        if ((SlotBase ^ Base) & SlotMask & BlockMask)
            continue;

        if ((SlotBase & MTRR_TYPE_MASK) != PAT_WC || (SlotMask & ~BlockMask) == 0)
            return TRUE;
    }

    if (Free == KiWriteCombineSlots)
        return FALSE;

    Range.Slot = Free;
    Range.Base = Base | PAT_WC;
    Range.Mask = BlockMask | MTRR_MASK_VALID;
    KeIpiGenericCall(KiLoadMtrrRange, (ULONG_PTR)&Range);
    DPRINT1("Write-combining range %lu: %I64x, %I64x bytes\n", Free, Base, Size);
    return TRUE;
}

VOID
KiSetWriteCombineRange(
    _In_ ULONG64 PhysicalAddress,
    _In_ ULONG64 NumberOfBytes)
{
    ULONG64 Base = PhysicalAddress & ~(ULONG64)(PAGE_SIZE - 1);
    ULONG64 End = PhysicalAddress + NumberOfBytes;
    ULONG64 Size, Smallest;
    KIRQL OldIrql;

    if (KiWriteCombineSlots == 0 || NumberOfBytes == 0 || End < PhysicalAddress ||
        End > (KiMtrrAddressMask | (PAGE_SIZE - 1)) || Base < MTRR_FIXED_RANGE_END)
    {
        return;
    }

    End = (End + PAGE_SIZE - 1) & ~(ULONG64)(PAGE_SIZE - 1);
    Smallest = (End - Base) / 8;

    KeAcquireSpinLock(&KiMtrrLock, &OldIrql);
    if ((__readmsr(MSR_MTRR_DEF_TYPE) & (MTRR_DEF_TYPE_ENABLE | MTRR_TYPE_MASK)) == (MTRR_DEF_TYPE_ENABLE | PAT_UC))
    {
        for (; Base < End; Base += Size)
        {
            Size = Base & (0 - Base);
            while (Size > End - Base)
                Size >>= 1;

            if (Size >= Smallest && !KiAddWriteCombineBlock(Base, Size))
                break;
        }
    }
    KeReleaseSpinLock(&KiMtrrLock, OldIrql);
}

CODE_SEG("INIT")
VOID
NTAPI
KiInitializeMTRR(IN BOOLEAN FinalCpu)
{
    CPU_INFO CpuInfo;
    ULONG64 Capabilities;
    ULONG AddressBits = 36;

    /* These processors either have no PAT or may leave a write-combining page uncached when its MTRR says uncached */
    if (!FinalCpu || KiGetCpuVendor() != CPU_INTEL || KeI386CpuType != 6 || (KeI386CpuStep >> 8) >= 15)
        return;

    Capabilities = __readmsr(MSR_MTRR_CAP);
    if (!(Capabilities & MTRR_CAP_WRITE_COMBINING))
        return;

    KiCpuId(&CpuInfo, 0x80000000);
    if (CpuInfo.Eax >= 0x80000008 && CpuInfo.Eax < 0x80010000)
    {
        KiCpuId(&CpuInfo, 0x80000008);
        AddressBits = CpuInfo.Eax & 0xFF;
    }
    ASSERT(AddressBits >= 32 && AddressBits < 64);

    KiMtrrAddressMask = ((1ULL << AddressBits) - 1) & ~(ULONG64)(PAGE_SIZE - 1);
    KiWriteCombineSlots = (ULONG)(Capabilities & MTRR_CAP_VARIABLE_COUNT);
}

CODE_SEG("INIT")
VOID
NTAPI
KiAmdK6InitializeMTRR(VOID)
{
    /* FIXME: Support this */
    DPRINT("AMD MTRR support detected but not yet taken advantage of\n");
}
