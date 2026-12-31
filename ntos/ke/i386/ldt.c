/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     i386 local descriptor table entries for user processes
 * COPYRIGHT:   Copyright David Welch <welch@cwcom.net>
 *              Copyright Stefan Ginsberg <stefan.ginsberg@reactos.org>
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

typedef struct _KI_LDT_CHANGE
{
    PKPROCESS Process;
    KGDTENTRY Descriptor;
} KI_LDT_CHANGE, *PKI_LDT_CHANGE;

EX_PUSH_LOCK KiLdtLock;
static KSPIN_LOCK GdtLock;

NTSTATUS
NTAPI
Ke386GetGdtEntryThread(
    _In_ PKTHREAD Thread,
    _In_ ULONG Offset,
    _In_ PKGDTENTRY Descriptor)
{
    if (Offset >= (KGDT_NUMBER * sizeof(KGDTENTRY)))
    {
        return STATUS_ACCESS_VIOLATION;
    }

    if (Offset == KGDT_LDT)
    {
        RtlCopyMemory(Descriptor,
                      &Thread->Process->LdtDescriptor,
                      sizeof(KGDTENTRY));
    }
    else
    {
        RtlCopyMemory(Descriptor,
                      (PVOID)(((ULONG_PTR)KeGetPcr()->GDT) + Offset),
                      sizeof(KGDTENTRY));

        if (Offset == KGDT_R3_TEB)
        {
            Descriptor->BaseLow =
                (USHORT)((ULONG_PTR)(Thread->Teb) & 0xFFFF);
            Descriptor->HighWord.Bytes.BaseMid =
                (UCHAR)((ULONG_PTR)(Thread->Teb) >> 16);
            Descriptor->HighWord.Bytes.BaseHi =
                (UCHAR)((ULONG_PTR)(Thread->Teb) >> 24);
        }
    }

    return STATUS_SUCCESS;
}

VOID
KeSetBaseGdtSelector(
    ULONG Entry,
    PVOID Base)
{
   KIRQL oldIrql;
   PUSHORT Gdt;

   DPRINT("KeSetBaseGdtSelector(Entry %x, Base %p)\n", Entry, Base);

   KeAcquireSpinLock(&GdtLock, &oldIrql);

   Gdt = (PUSHORT)KeGetPcr()->GDT;
   Entry = (Entry & (~0x3)) / 2;

   Gdt[Entry + 1] = (USHORT)(((ULONG)Base) & 0xffff);

   Gdt[Entry + 2] = Gdt[Entry + 2] & ~(0xff);
   Gdt[Entry + 2] = (USHORT)(Gdt[Entry + 2] |
     ((((ULONG)Base) & 0xff0000) >> 16));

   Gdt[Entry + 3] = Gdt[Entry + 3] & ~(0xff00);
   Gdt[Entry + 3] = (USHORT)(Gdt[Entry + 3] |
     ((((ULONG)Base) & 0xff000000) >> 16));

   DPRINT("%x %x %x %x\n",
	   Gdt[Entry + 0],
	   Gdt[Entry + 1],
	   Gdt[Entry + 2],
	   Gdt[Entry + 3]);

   KeReleaseSpinLock(&GdtLock, oldIrql);
}

VOID
KiLoadProcessLdt(
    _In_ PKPROCESS Process)
{
    ULONG_PTR Flags = __readeflags();

    _disable();

    if (Process->LdtDescriptor.LimitLow)
    {
        ((PKGDTENTRY)KeGetPcr()->GDT)[KGDT_LDT / sizeof(KGDTENTRY)] = Process->LdtDescriptor;
        Ke386SetLocalDescriptorTable(KGDT_LDT);
    }
    else
    {
        Ke386SetLocalDescriptorTable(0);
    }

    if (Flags & EFLAGS_INTERRUPT_MASK) _enable();
}

PVOID
KiGetProcessLdt(
    _In_ PKPROCESS Process,
    _Out_ PULONG Size)
{
    PKGDTENTRY Descriptor = &Process->LdtDescriptor;
    ULONG_PTR Base;

    Base = Descriptor->BaseLow |
           ((ULONG)Descriptor->HighWord.Bytes.BaseMid << 16) |
           ((ULONG)Descriptor->HighWord.Bytes.BaseHi << 24);

    *Size = Base ? (Descriptor->LimitLow | ((ULONG)Descriptor->HighWord.Bits.LimitHi << 16)) + 1 : 0;
    return (PVOID)Base;
}

static
ULONG_PTR
NTAPI
KiSetProcessLdt(
    _In_ ULONG_PTR Argument)
{
    PKI_LDT_CHANGE Change = (PKI_LDT_CHANGE)Argument;

    ASSERT(Change->Descriptor.LimitLow >= Change->Process->LdtDescriptor.LimitLow);

    Change->Process->LdtDescriptor = Change->Descriptor;
    if (KeGetCurrentThread()->ApcState.Process == Change->Process) KiLoadProcessLdt(Change->Process);

    return 0;
}

static
NTSTATUS
KiGrowProcessLdt(
    _In_ PEPROCESS Process,
    _In_ ULONG Size)
{
    KI_LDT_CHANGE Change = { &Process->Pcb };
    PVOID OldTable, NewTable;
    ULONG OldSize;
    NTSTATUS Status;

    OldTable = KiGetProcessLdt(&Process->Pcb, &OldSize);
    if (Size <= OldSize) return STATUS_SUCCESS;

    Size = ROUND_TO_PAGES(Size);

    Status = PsChargeProcessNonPagedPoolQuota(Process, Size - OldSize);
    if (!NT_SUCCESS(Status)) return Status;

    NewTable = ExAllocatePoolZero(NonPagedPoolNx, Size, TAG_LDT);
    if (!NewTable)
    {
        PsReturnProcessNonPagedPoolQuota(Process, Size - OldSize);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    if (OldTable) RtlCopyMemory(NewTable, OldTable, OldSize);

    Change.Descriptor.LimitLow = (USHORT)(Size - 1);
    Change.Descriptor.BaseLow = (USHORT)(ULONG_PTR)NewTable;
    Change.Descriptor.HighWord.Bytes.BaseMid = (UCHAR)((ULONG_PTR)NewTable >> 16);
    Change.Descriptor.HighWord.Bytes.Flags1 = 0x82;
    Change.Descriptor.HighWord.Bytes.BaseHi = (UCHAR)((ULONG_PTR)NewTable >> 24);

    KeIpiGenericCall(KiSetProcessLdt, (ULONG_PTR)&Change);

    if (OldTable) ExFreePoolWithTag(OldTable, TAG_LDT);
    return STATUS_SUCCESS;
}

static
VOID
KiSetLdtEntry(
    _In_ PEPROCESS Process,
    _In_ ULONG Offset,
    _In_ PLDT_ENTRY Entry)
{
    ULONG Size;
    volatile ULONG *Target = (volatile ULONG *)((ULONG_PTR)KiGetProcessLdt(&Process->Pcb, &Size) + Offset);
    ULONG Value[2];

    ASSERT(Offset + sizeof(LDT_ENTRY) <= Size);
    RtlCopyMemory(Value, Entry, sizeof(Value));

    Target[1] = 0;
    KeMemoryBarrier();
    Target[0] = Value[0];
    KeMemoryBarrier();
    Target[1] = Value[1];
}

BOOLEAN PspIsDescriptorValid(PLDT_ENTRY ldt_entry)
{
  ULONG Base, SegLimit;

  if(!ldt_entry->HighWord.Bits.Type &&
     !ldt_entry->HighWord.Bits.Dpl)
       return TRUE;

  if(!(ldt_entry->HighWord.Bits.Type & 0x10) ||
     (ldt_entry->HighWord.Bits.Type & 0x8 &&
      ldt_entry->HighWord.Bits.Type & 0x4) ||
     ldt_entry->HighWord.Bits.Dpl != 3 ||
     ldt_entry->HighWord.Bits.Reserved_0) return FALSE;

  if(!ldt_entry->HighWord.Bits.Pres) return TRUE;

  Base=ldt_entry->BaseLow | (ldt_entry->HighWord.Bytes.BaseMid << 16) |
             ((ULONG)ldt_entry->HighWord.Bytes.BaseHi << 24);

  SegLimit=ldt_entry->LimitLow |
                 (ldt_entry->HighWord.Bits.LimitHi << 16);

  if(ldt_entry->HighWord.Bits.Type & 0x4)
  {
    SegLimit=(ldt_entry->HighWord.Bits.Default_Big) ? -1 : (USHORT)-1;

  } else if(ldt_entry->HighWord.Bits.Granularity)
  {
    SegLimit=(SegLimit << 12) | 0xfff;
  }

  if ((Base + SegLimit > (ULONG_PTR) MmHighestUserAddress) ||
      (Base > Base+SegLimit))
  {
    return FALSE;
  }

  return ( TRUE);
}

NTSTATUS
NTAPI
NtSetLdtEntries(
    _In_ ULONG Selector1,
    _In_ LDT_ENTRY LdtEntry1,
    _In_ ULONG Selector2,
    _In_ LDT_ENTRY LdtEntry2)
{
    PEPROCESS Process = PsGetCurrentProcess();
    NTSTATUS Status;

    PAGED_CODE();

    if ((Selector1 & ~0xffff) || (Selector2 & ~0xffff)) return STATUS_INVALID_LDT_DESCRIPTOR;

    Selector1 &= ~0x7;
    Selector2 &= ~0x7;

    if ((Selector1 && !PspIsDescriptorValid(&LdtEntry1)) ||
        (Selector2 && !PspIsDescriptorValid(&LdtEntry2)))
    {
        return STATUS_INVALID_LDT_DESCRIPTOR;
    }

    if (!Selector1 && !Selector2) return STATUS_SUCCESS;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&KiLdtLock);

    Status = KiGrowProcessLdt(Process, max(Selector1, Selector2) + sizeof(LDT_ENTRY));
    if (NT_SUCCESS(Status))
    {
        if (Selector1) KiSetLdtEntry(Process, Selector1, &LdtEntry1);
        if (Selector2) KiSetLdtEntry(Process, Selector2, &LdtEntry2);
    }

    ExReleasePushLockExclusive(&KiLdtLock);
    KeLeaveCriticalRegion();

    return Status;
}
