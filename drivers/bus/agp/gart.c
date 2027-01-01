/*
 * PROJECT:     LiberNT AGP bus filter driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Aperture reservations, the translation table and the bus interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp.h"

#define NDEBUG
#include <debug.h>

#define AGP_FREE_BATCH          16
#define AGP_MAX_ALLOCATION      1024
#define AGP_MAX_APERTURE_PAGES  (1UL << (31 - PAGE_SHIFT))
#define AGP_SELF_TEST_PAGES     2

C_ASSERT(AGP_MAX_ALLOCATION % AGP_GRANULE_PAGES == 0);

static
ULONG
AgpEncodeEntry(
    _In_ PAGP_DEVICE Device,
    _In_ ULONG Frame)
{
    ASSERT(Frame != 0 && Frame <= AGP_FRAME_MASK);
    return (Frame << PAGE_SHIFT) | Device->Backend->EntryFlags;
}

static
NTSTATUS
AgpFlushTable(
    _In_ PAGP_DEVICE Device)
{
    NTSTATUS Status;
    KIRQL OldIrql;

    (VOID)Device->Table[0];
    KeAcquireSpinLock(&Device->HardwareLock, &OldIrql);
    Status = Device->Backend->FlushTlb(Device);
    KeReleaseSpinLock(&Device->HardwareLock, OldIrql);
    if (!NT_SUCCESS(Status))
        DPRINT1("The chipset did not finish the table flush (0x%08lx)\n", Status);
    return Status;
}

static
PAGP_RANGE
AgpFindRange(
    _In_ PAGP_DEVICE Device,
    _In_ PVOID MapHandle)
{
    PLIST_ENTRY Entry;

    for (Entry = Device->Ranges.Flink; Entry != &Device->Ranges; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, AGP_RANGE, Entry) == MapHandle)
            return MapHandle;
    }

    return NULL;
}

static
PAGP_RANGE
AgpFindPages(
    _In_ PAGP_DEVICE Device,
    _In_ PVOID MapHandle,
    _In_ ULONG PageCount,
    _In_ ULONG Offset)
{
    PAGP_RANGE Range = AgpFindRange(Device, MapHandle);

    if (Range == NULL || PageCount == 0 || Offset >= Range->PageCount || PageCount > Range->PageCount - Offset)
        return NULL;

    ASSERT(Range->FirstPage + Range->PageCount <= Device->AperturePages);
    return Range;
}

static
BOOLEAN
AgpMdlHolds(
    _In_ PMDL Mdl,
    _In_ ULONG PageCount)
{
    return ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), MmGetMdlByteCount(Mdl)) >= PageCount;
}

static
VOID
AgpReleaseFrames(
    _In_ PAGP_DEVICE Device,
    _Inout_ PAGP_RANGE Range,
    _In_ ULONG Offset,
    _In_ ULONG PageCount,
    _In_ ULONG Kind)
{
    struct
    {
        MDL Mdl;
        PFN_NUMBER Pages[AGP_FREE_BATCH];
    } Batch;
    BOOLEAN Flushed;
    ULONG Changed = 0;
    ULONG Count = 0;
    ULONG i;

    for (i = Offset; i < Offset + PageCount; i++)
    {
        if (Range->Frames[i] == 0 || (Range->Frames[i] & Kind) != Kind)
            continue;
        Device->Table[Range->FirstPage + i] = Device->ScratchEntry;
        Changed++;
    }
    if (Changed == 0)
        return;

    Flushed = NT_SUCCESS(AgpFlushTable(Device));
    if (!Flushed)
        DPRINT1("Keeping %lu pages the chipset may still use\n", Changed);

    RtlZeroMemory(&Batch, sizeof(Batch));
    for (i = Offset; i < Offset + PageCount; i++)
    {
        ULONG Frame = Range->Frames[i];

        if (Frame == 0 || (Frame & Kind) != Kind)
            continue;
        Range->Frames[i] = 0;
        if (!Flushed || !(Frame & AGP_FRAME_OWNED))
            continue;

        Batch.Pages[Count++] = Frame & AGP_FRAME_MASK;
        if (Count == AGP_FREE_BATCH)
        {
            MmInitializeMdl(&Batch.Mdl, NULL, Count * PAGE_SIZE);
            Batch.Mdl.MdlFlags |= MDL_PAGES_LOCKED;
            MmFreePagesFromMdl(&Batch.Mdl);
            Count = 0;
        }
    }
    if (Count != 0)
    {
        MmInitializeMdl(&Batch.Mdl, NULL, Count * PAGE_SIZE);
        Batch.Mdl.MdlFlags |= MDL_PAGES_LOCKED;
        MmFreePagesFromMdl(&Batch.Mdl);
    }
}

static
NTSTATUS
AgpBackPages(
    _In_ PAGP_DEVICE Device,
    _Inout_ PAGP_RANGE Range,
    _In_ ULONG Offset,
    _In_ ULONG PageCount)
{
    PHYSICAL_ADDRESS Low, High, Skip;
    PPFN_NUMBER Pages;
    ULONG Count, i;
    PMDL Mdl;

    Low.QuadPart = 0;
    High.QuadPart = MAXULONG;
    while (PageCount != 0)
    {
        Mdl = NULL;
        Count = min(PageCount, AGP_MAX_ALLOCATION);
        if (Count >= AGP_GRANULE_PAGES)
        {
            Count &= ~(AGP_GRANULE_PAGES - 1);
            Skip.QuadPart = AGP_GRANULE_PAGES * PAGE_SIZE;
            Mdl = MmAllocatePagesForMdlEx(Low,
                                          High,
                                          Skip,
                                          Count * PAGE_SIZE,
                                          Range->CacheType,
                                          MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS | MM_ALLOCATE_FULLY_REQUIRED | MM_ALLOCATE_NO_WAIT);
        }
        if (Mdl == NULL)
        {
            Skip.QuadPart = 0;
            Mdl = MmAllocatePagesForMdlEx(Low, High, Skip, Count * PAGE_SIZE, Range->CacheType, MM_ALLOCATE_FULLY_REQUIRED);
        }
        if (Mdl == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        ASSERT(MmGetMdlByteCount(Mdl) == Count * PAGE_SIZE);
        Pages = MmGetMdlPfnArray(Mdl);
        for (i = 0; i < Count; i++)
        {
            ASSERT(Range->Frames[Offset + i] == 0);
            Range->Frames[Offset + i] = (ULONG)Pages[i] | AGP_FRAME_OWNED | AGP_FRAME_NEW;
            Device->Table[Range->FirstPage + Offset + i] = AgpEncodeEntry(Device, (ULONG)Pages[i]);
        }
        ExFreePool(Mdl);

        Offset += Count;
        PageCount -= Count;
    }

    return STATUS_SUCCESS;
}

static
VOID
AgpDestroyRange(
    _In_ PAGP_DEVICE Device,
    _In_ PAGP_RANGE Range)
{
    AgpReleaseFrames(Device, Range, 0, Range->PageCount, 0);
    RtlClearBits(&Device->Granules,
                 Range->FirstPage >> AGP_GRANULE_SHIFT,
                 (Range->PageCount + AGP_GRANULE_PAGES - 1) >> AGP_GRANULE_SHIFT);
    RemoveEntryList(&Range->Entry);
    ExFreePoolWithTag(Range, TAG_AGP);
}

static
NTSTATUS
NTAPI
AgpReserveMemory(
    _In_ PVOID AgpContext,
    _In_ ULONG NumberOfPages,
    _In_ MEMORY_CACHING_TYPE MemoryType,
    _Out_ PVOID *MapHandle,
    _Out_opt_ PHYSICAL_ADDRESS *PhysicalAddress)
{
    PAGP_DEVICE Device = AgpContext;
    NTSTATUS Status = STATUS_INSUFFICIENT_RESOURCES;
    PAGP_RANGE Range;
    ULONG First;

    PAGED_CODE();

    *MapHandle = NULL;
    if (NumberOfPages == 0)
        return STATUS_INVALID_PARAMETER;
    if (MemoryType != MmNonCached && MemoryType != MmWriteCombined)
        return STATUS_NOT_SUPPORTED;

    ExAcquireFastMutex(&Device->Lock);
    if (!Device->Ready)
    {
        Status = STATUS_DEVICE_NOT_READY;
        goto Exit;
    }
    if (NumberOfPages > Device->AperturePages)
        goto Exit;

    Range = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(AGP_RANGE, Frames) + NumberOfPages * sizeof(ULONG), TAG_AGP);
    if (Range == NULL)
        goto Exit;

    First = RtlFindClearBitsAndSet(&Device->Granules, (NumberOfPages + AGP_GRANULE_PAGES - 1) >> AGP_GRANULE_SHIFT, 0);
    if (First == MAXULONG)
    {
        ExFreePoolWithTag(Range, TAG_AGP);
        goto Exit;
    }

    RtlZeroMemory(Range, FIELD_OFFSET(AGP_RANGE, Frames) + NumberOfPages * sizeof(ULONG));
    Range->FirstPage = First << AGP_GRANULE_SHIFT;
    Range->PageCount = NumberOfPages;
    Range->CacheType = MemoryType;
    InsertTailList(&Device->Ranges, &Range->Entry);

    *MapHandle = Range;
    if (PhysicalAddress != NULL)
        PhysicalAddress->QuadPart = Device->ApertureBase.QuadPart + ((ULONG64)Range->FirstPage << PAGE_SHIFT);
    Status = STATUS_SUCCESS;

Exit:
    ExReleaseFastMutex(&Device->Lock);
    return Status;
}

static
NTSTATUS
NTAPI
AgpReleaseMemory(
    _In_ PVOID AgpContext,
    _In_ PVOID MapHandle)
{
    PAGP_DEVICE Device = AgpContext;
    PAGP_RANGE Range;

    PAGED_CODE();

    ExAcquireFastMutex(&Device->Lock);
    Range = AgpFindRange(Device, MapHandle);
    if (Range != NULL)
        AgpDestroyRange(Device, Range);
    ExReleaseFastMutex(&Device->Lock);

    return Range != NULL ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

static
NTSTATUS
NTAPI
AgpCommitMemory(
    _In_ PVOID AgpContext,
    _In_ PVOID MapHandle,
    _In_ ULONG NumberOfPages,
    _In_ ULONG OffsetInPages,
    _Inout_opt_ PMDL Mdl,
    _Out_ PHYSICAL_ADDRESS *MemoryBase)
{
    PAGP_DEVICE Device = AgpContext;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;
    ULONG End, i, Next;
    PAGP_RANGE Range;

    PAGED_CODE();

    ExAcquireFastMutex(&Device->Lock);
    Range = AgpFindPages(Device, MapHandle, NumberOfPages, OffsetInPages);
    if (Range == NULL || (Mdl != NULL && !AgpMdlHolds(Mdl, NumberOfPages)))
        goto Exit;

    End = OffsetInPages + NumberOfPages;
    for (i = OffsetInPages; i < End; i++)
    {
        if (Range->Frames[i] != 0 && !(Range->Frames[i] & AGP_FRAME_OWNED))
            goto Exit;
    }

    Status = STATUS_SUCCESS;
    for (i = OffsetInPages; i < End && NT_SUCCESS(Status); i = Next)
    {
        Next = i + 1;
        if (Range->Frames[i] != 0)
            continue;
        while (Next < End && Range->Frames[Next] == 0)
            Next++;
        Status = AgpBackPages(Device, Range, i, Next - i);
    }
    if (NT_SUCCESS(Status))
        Status = AgpFlushTable(Device);
    if (!NT_SUCCESS(Status))
    {
        AgpReleaseFrames(Device, Range, OffsetInPages, NumberOfPages, AGP_FRAME_NEW);
        goto Exit;
    }

    for (i = 0; i < NumberOfPages; i++)
    {
        Range->Frames[OffsetInPages + i] &= ~AGP_FRAME_NEW;
        if (Mdl != NULL)
            MmGetMdlPfnArray(Mdl)[i] = Range->Frames[OffsetInPages + i] & AGP_FRAME_MASK;
    }
    MemoryBase->QuadPart = Device->ApertureBase.QuadPart + ((ULONG64)(Range->FirstPage + OffsetInPages) << PAGE_SHIFT);

Exit:
    ExReleaseFastMutex(&Device->Lock);
    return Status;
}

static
NTSTATUS
AgpDropPages(
    _In_ PAGP_DEVICE Device,
    _In_ PVOID MapHandle,
    _In_ ULONG NumberOfPages,
    _In_ ULONG OffsetInPages,
    _In_ ULONG Owned)
{
    PAGP_RANGE Range;
    ULONG i;

    PAGED_CODE();

    ExAcquireFastMutex(&Device->Lock);
    Range = AgpFindPages(Device, MapHandle, NumberOfPages, OffsetInPages);
    for (i = 0; Range != NULL && i < NumberOfPages; i++)
    {
        ULONG Frame = Range->Frames[OffsetInPages + i];

        if (Frame != 0 && (Frame & AGP_FRAME_OWNED) != Owned)
            Range = NULL;
    }
    if (Range != NULL)
        AgpReleaseFrames(Device, Range, OffsetInPages, NumberOfPages, Owned);
    ExReleaseFastMutex(&Device->Lock);

    return Range != NULL ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

static
NTSTATUS
NTAPI
AgpFreeMemory(
    _In_ PVOID AgpContext,
    _In_ PVOID MapHandle,
    _In_ ULONG NumberOfPages,
    _In_ ULONG OffsetInPages)
{
    return AgpDropPages(AgpContext, MapHandle, NumberOfPages, OffsetInPages, AGP_FRAME_OWNED);
}

static
NTSTATUS
NTAPI
AgpUnMapMemory(
    _In_ PVOID AgpContext,
    _In_ PVOID MapHandle,
    _In_ ULONG NumberOfPages,
    _In_ ULONG OffsetInPages,
    _In_ PMDL Mdl)
{
    UNREFERENCED_PARAMETER(Mdl);
    return AgpDropPages(AgpContext, MapHandle, NumberOfPages, OffsetInPages, 0);
}

static
NTSTATUS
NTAPI
AgpGetMappedPages(
    _In_ PVOID AgpContext,
    _In_ PVOID MapHandle,
    _In_ ULONG NumberOfPages,
    _In_ ULONG OffsetInPages,
    _Out_ PMDL Mdl)
{
    PAGP_DEVICE Device = AgpContext;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;
    PAGP_RANGE Range;
    ULONG i;

    PAGED_CODE();

    ExAcquireFastMutex(&Device->Lock);
    Range = AgpFindPages(Device, MapHandle, NumberOfPages, OffsetInPages);
    if (Range == NULL || !AgpMdlHolds(Mdl, NumberOfPages))
        goto Exit;

    for (i = 0; i < NumberOfPages; i++)
    {
        if (Range->Frames[OffsetInPages + i] == 0)
            goto Exit;
        MmGetMdlPfnArray(Mdl)[i] = Range->Frames[OffsetInPages + i] & AGP_FRAME_MASK;
    }
    Status = STATUS_SUCCESS;

Exit:
    ExReleaseFastMutex(&Device->Lock);
    return Status;
}

static
NTSTATUS
NTAPI
AgpMapMemory(
    _In_ PVOID AgpContext,
    _In_ PVOID MapHandle,
    _In_ ULONG NumberOfPages,
    _In_ ULONG OffsetInPages,
    _In_ PMDL Mdl,
    _Out_ PHYSICAL_ADDRESS *MemoryBase)
{
    PAGP_DEVICE Device = AgpContext;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;
    PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
    PAGP_RANGE Range;
    ULONG i;

    PAGED_CODE();

    ExAcquireFastMutex(&Device->Lock);
    Range = AgpFindPages(Device, MapHandle, NumberOfPages, OffsetInPages);
    if (Range == NULL || !AgpMdlHolds(Mdl, NumberOfPages))
        goto Exit;

    for (i = 0; i < NumberOfPages; i++)
    {
        if (Range->Frames[OffsetInPages + i] != 0 || Pages[i] == 0 || Pages[i] > AGP_FRAME_MASK)
            goto Exit;
    }

    KeInvalidateAllCaches();
    for (i = 0; i < NumberOfPages; i++)
    {
        Range->Frames[OffsetInPages + i] = (ULONG)Pages[i];
        Device->Table[Range->FirstPage + OffsetInPages + i] = AgpEncodeEntry(Device, (ULONG)Pages[i]);
    }
    Status = AgpFlushTable(Device);
    if (!NT_SUCCESS(Status))
    {
        AgpReleaseFrames(Device, Range, OffsetInPages, NumberOfPages, 0);
        goto Exit;
    }
    MemoryBase->QuadPart = Device->ApertureBase.QuadPart + ((ULONG64)(Range->FirstPage + OffsetInPages) << PAGE_SHIFT);

Exit:
    ExReleaseFastMutex(&Device->Lock);
    return Status;
}

static
NTSTATUS
NTAPI
AgpSetRate(
    _In_ PVOID AgpContext,
    _In_ ULONG AgpRate)
{
    PAGP_DEVICE Device = AgpContext;
    NTSTATUS Status = STATUS_DEVICE_NOT_READY;

    PAGED_CODE();

    ExAcquireFastMutex(&Device->Lock);
    if (Device->Ready)
        Status = AgpProgramRate(Device, AgpRate);
    ExReleaseFastMutex(&Device->Lock);
    return Status;
}

static
NTSTATUS
NTAPI
AgpFlushChipsetCaches(
    _In_ PVOID AgpContext)
{
    PAGP_DEVICE Device = AgpContext;

    KeInvalidateAllCaches();
    if (Device->Ready)
        (VOID)Device->Table[0];
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
AgpCheckIntegrity(
    _In_ PVOID AgpContext)
{
    PAGP_DEVICE Device = AgpContext;
    ULONG Bad = 0;
    PLIST_ENTRY Entry;
    ULONG i;

    PAGED_CODE();

    ExAcquireFastMutex(&Device->Lock);
    if (Device->Ready)
    {
        for (i = 0; i < Device->AperturePages; i++)
        {
            if (!RtlCheckBit(&Device->Granules, i >> AGP_GRANULE_SHIFT) && Device->Table[i] != Device->ScratchEntry)
                Bad++;
        }
        for (Entry = Device->Ranges.Flink; Entry != &Device->Ranges; Entry = Entry->Flink)
        {
            PAGP_RANGE Range = CONTAINING_RECORD(Entry, AGP_RANGE, Entry);

            for (i = 0; i < ALIGN_UP_BY(Range->PageCount, AGP_GRANULE_PAGES); i++)
            {
                ULONG Expected = Device->ScratchEntry;

                if (i < Range->PageCount && Range->Frames[i] != 0)
                    Expected = AgpEncodeEntry(Device, Range->Frames[i] & AGP_FRAME_MASK);
                if (Device->Table[Range->FirstPage + i] != Expected)
                    Bad++;
            }
        }
    }
    ExReleaseFastMutex(&Device->Lock);

    if (Bad == 0)
        return STATUS_SUCCESS;
    DPRINT1("%lu entries of the AGP table are damaged\n", Bad);
    return STATUS_DRIVER_INTERNAL_ERROR;
}

static
VOID
NTAPI
AgpInterfaceReference(
    _In_ PVOID Context)
{
    PAGP_DEVICE Device = Context;

    InterlockedIncrement(&Device->References);
    if (Device->Self != NULL)
        ObReferenceObject(Device->Self);
}

static
VOID
NTAPI
AgpInterfaceDereference(
    _In_ PVOID Context)
{
    PAGP_DEVICE Device = Context;
    PDEVICE_OBJECT Self = Device->Self;

    ASSERT(Device->References > 0);
    InterlockedDecrement(&Device->References);
    if (Self != NULL)
        ObDereferenceObject(Self);
}

NTSTATUS
AgpQueryInterface(
    _Inout_ PAGP_DEVICE Device,
    _Inout_ PAGP_BUS_INTERFACE_STANDARD Interface,
    _In_ USHORT Size,
    _In_ USHORT Version)
{
    static const USHORT Sizes[] =
    {
        0,
        AGP_BUS_INTERFACE_V1_SIZE,
        AGP_BUS_INTERFACE_V2_SIZE,
        AGP_BUS_INTERFACE_V3_SIZE,
        AGP_BUS_INTERFACE_V4_SIZE
    };
    AGP_BUS_INTERFACE_STANDARD Full;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Version < AGP_BUS_INTERFACE_V1 || Version > AGP_BUS_INTERFACE_V4)
        return STATUS_NOT_SUPPORTED;
    if (Size < Sizes[Version])
        return STATUS_BUFFER_TOO_SMALL;

    ExAcquireFastMutex(&Device->Lock);
    if (!Device->Ready)
        Status = STATUS_NOT_SUPPORTED;
    else if (Device->Command == 0)
        Status = AgpProgramRate(Device, 0);
    if (NT_SUCCESS(Status))
        AgpInterfaceReference(Device);
    ExReleaseFastMutex(&Device->Lock);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Full, sizeof(Full));
    Full.Size = Sizes[Version];
    Full.Version = Version;
    Full.AgpContext = Device;
    Full.InterfaceReference = AgpInterfaceReference;
    Full.InterfaceDereference = AgpInterfaceDereference;
    Full.Capabilities = AGP_CAPABILITIES_MAP_PHYSICAL;
    Full.ReserveMemory = AgpReserveMemory;
    Full.ReleaseMemory = AgpReleaseMemory;
    Full.CommitMemory = AgpCommitMemory;
    Full.FreeMemory = AgpFreeMemory;
    Full.GetMappedPages = AgpGetMappedPages;
    Full.SetRate = AgpSetRate;
    Full.AgpSize = (SIZE_T)Device->AperturePages << PAGE_SHIFT;
    Full.AgpBase = Device->ApertureBase;
    Full.MaxPhysicalAddress.QuadPart = MAXULONG;
    Full.MapMemory = AgpMapMemory;
    Full.UnMapMemory = AgpUnMapMemory;
    Full.FlushChipsetCaches = AgpFlushChipsetCaches;
    Full.CheckIntegrity = AgpCheckIntegrity;
    RtlCopyMemory(Interface, &Full, Sizes[Version]);
    return STATUS_SUCCESS;
}

static
BOOLEAN
AgpWindowShows(
    _In_ volatile ULONG *Window,
    _In_ ULONG FirstPattern,
    _In_ ULONG SecondPattern)
{
    ULONG i;

    for (i = 0; i < AGP_ENTRIES_PER_PAGE; i++)
    {
        if (Window[i] != (FirstPattern | i) || Window[AGP_ENTRIES_PER_PAGE + i] != (SecondPattern | i))
        {
            DPRINT1("Aperture shows 0x%08lx and 0x%08lx at entry %lu, expected 0x%08lx and 0x%08lx\n",
                    Window[i], Window[AGP_ENTRIES_PER_PAGE + i], i, FirstPattern | i, SecondPattern | i);
            return FALSE;
        }
    }

    return TRUE;
}

static
NTSTATUS
AgpSelfTest(
    _In_ PAGP_DEVICE Device)
{
    const ULONG Patterns[AGP_SELF_TEST_PAGES] = { 0xA55A0000, 0x3CC30000 };
    PHYSICAL_ADDRESS Low, High, Boundary;
    NTSTATUS Status = STATUS_INSUFFICIENT_RESOURCES;
    volatile ULONG *Window = NULL;
    PULONG Pages;
    ULONG First, i;

    Low.QuadPart = Boundary.QuadPart = 0;
    High.QuadPart = MAXULONG;
    Pages = MmAllocateContiguousMemorySpecifyCache(AGP_SELF_TEST_PAGES * PAGE_SIZE, Low, High, Boundary, MmNonCached);
    if (Pages == NULL)
        return Status;
    Window = MmMapIoSpace(Device->ApertureBase, AGP_SELF_TEST_PAGES * PAGE_SIZE, MmNonCached);
    if (Window == NULL)
        goto Exit;

    for (i = 0; i < AGP_SELF_TEST_PAGES * AGP_ENTRIES_PER_PAGE; i++)
        ((volatile ULONG *)Pages)[i] = Patterns[i / AGP_ENTRIES_PER_PAGE] | (i % AGP_ENTRIES_PER_PAGE);
    First = (ULONG)(MmGetPhysicalAddress(Pages).QuadPart >> PAGE_SHIFT);

    Device->Table[0] = AgpEncodeEntry(Device, First);
    Device->Table[1] = AgpEncodeEntry(Device, First + 1);
    Status = AgpFlushTable(Device);
    if (NT_SUCCESS(Status) && !AgpWindowShows(Window, Patterns[0], Patterns[1]))
        Status = STATUS_DEVICE_HARDWARE_ERROR;

    if (NT_SUCCESS(Status))
    {
        Device->Table[0] = AgpEncodeEntry(Device, First + 1);
        Device->Table[1] = AgpEncodeEntry(Device, First);
        Status = AgpFlushTable(Device);
        if (NT_SUCCESS(Status) && !AgpWindowShows(Window, Patterns[1], Patterns[0]))
            Status = STATUS_DEVICE_HARDWARE_ERROR;
    }

    Device->Table[0] = Device->ScratchEntry;
    Device->Table[1] = Device->ScratchEntry;
    if (NT_SUCCESS(Status))
        Status = AgpFlushTable(Device);

Exit:
    if (Window != NULL)
        MmUnmapIoSpace((PVOID)Window, AGP_SELF_TEST_PAGES * PAGE_SIZE);
    if (!NT_SUCCESS(Status) && Device->Enabled)
    {
        Device->Backend->Disable(Device);
        Device->Enabled = FALSE;
    }
    MmFreeContiguousMemorySpecifyCache(Pages, AGP_SELF_TEST_PAGES * PAGE_SIZE, MmNonCached);
    return Status;
}

static
PVOID
AgpAllocateTable(
    _In_ SIZE_T Bytes,
    _In_ ULONG MaximumAddress,
    _Out_ PPHYSICAL_ADDRESS Physical)
{
    PHYSICAL_ADDRESS Low, High, Boundary;
    PVOID Address;

    Low.QuadPart = 0;
    High.QuadPart = MaximumAddress;
    Boundary.QuadPart = Bytes;
    Address = MmAllocateContiguousMemorySpecifyCache(Bytes, Low, High, Boundary, MmNonCached);
    if (Address != NULL)
    {
        RtlZeroMemory(Address, Bytes);
        *Physical = MmGetPhysicalAddress(Address);
        ASSERT((Physical->LowPart & (PAGE_SIZE - 1)) == 0 && Physical->HighPart == 0);
    }
    return Address;
}

NTSTATUS
AgpStartAperture(
    _Inout_ PAGP_DEVICE Device)
{
    PHYSICAL_ADDRESS ScratchPhysical;
    ULONG64 Bytes;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();
    ASSERT(!Device->Ready && Device->Table == NULL && IsListEmpty(&Device->Ranges));

    Status = Device->Backend->QueryAperture(Device);
    if (!NT_SUCCESS(Status))
        goto Failed;

    Bytes = (ULONG64)Device->AperturePages << PAGE_SHIFT;
    if (Device->AperturePages < AGP_ENTRIES_PER_PAGE ||
        Device->AperturePages > AGP_MAX_APERTURE_PAGES ||
        (Device->AperturePages & (Device->AperturePages - 1)) != 0 ||
        Device->ApertureBase.QuadPart == 0 ||
        (Device->ApertureBase.QuadPart & (Bytes - 1)) != 0)
    {
        DPRINT1("Unusable aperture: base 0x%I64x, %lu pages\n", Device->ApertureBase.QuadPart, Device->AperturePages);
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
        goto Failed;
    }

    Status = STATUS_INSUFFICIENT_RESOURCES;
    Device->Table = AgpAllocateTable(Device->AperturePages * sizeof(ULONG), Device->Chipset->MaximumTableAddress, &Device->TablePhysical);
    Device->Scratch = AgpAllocateTable(PAGE_SIZE, MAXULONG, &ScratchPhysical);
    Device->GranuleBuffer = ExAllocatePoolWithTag(NonPagedPool,
                                                  ALIGN_UP_BY(Device->AperturePages >> AGP_GRANULE_SHIFT, 32) / 8,
                                                  TAG_AGP);
    if (Device->Table == NULL || Device->Scratch == NULL || Device->GranuleBuffer == NULL)
        goto Failed;

    RtlInitializeBitMap(&Device->Granules, Device->GranuleBuffer, Device->AperturePages >> AGP_GRANULE_SHIFT);
    RtlClearAllBits(&Device->Granules);
    Device->ScratchEntry = AgpEncodeEntry(Device, (ULONG)(ScratchPhysical.QuadPart >> PAGE_SHIFT));
    for (i = 0; i < Device->AperturePages; i++)
        Device->Table[i] = Device->ScratchEntry;

    if (Device->Backend->TwoLevel)
    {
        ULONG First = Device->ApertureBase.LowPart >> 22;

        Device->Directory = AgpAllocateTable(PAGE_SIZE, MAXULONG, &Device->DirectoryPhysical);
        if (Device->Directory == NULL)
            goto Failed;
        for (i = 0; i < Device->AperturePages / AGP_ENTRIES_PER_PAGE; i++)
            Device->Directory[First + i] = (Device->TablePhysical.LowPart + i * PAGE_SIZE) | Device->Backend->EntryFlags;
        (VOID)Device->Directory[First];
    }

    (VOID)Device->Table[Device->AperturePages - 1];
    Device->Enabled = TRUE;
    Status = Device->Backend->Enable(Device);
    if (NT_SUCCESS(Status))
        Status = AgpSelfTest(Device);
    if (!NT_SUCCESS(Status))
        goto Failed;

    Device->Ready = TRUE;
    DPRINT1("AGP aperture 0x%I64x, %lu MB, table 0x%I64x, self-test passed\n",
            Device->ApertureBase.QuadPart, Device->AperturePages >> (20 - PAGE_SHIFT), Device->TablePhysical.QuadPart);
    return STATUS_SUCCESS;

Failed:
    DPRINT1("AGP aperture not available (0x%08lx)\n", Status);
    AgpStopAperture(Device);
    return Status;
}

VOID
AgpStopAperture(
    _Inout_ PAGP_DEVICE Device)
{
    KIRQL OldIrql;

    PAGED_CODE();

    ExAcquireFastMutex(&Device->Lock);
    Device->Ready = FALSE;
    while (!IsListEmpty(&Device->Ranges))
        AgpDestroyRange(Device, CONTAINING_RECORD(Device->Ranges.Flink, AGP_RANGE, Entry));

    KeAcquireSpinLock(&Device->HardwareLock, &OldIrql);
    if (Device->Enabled)
        Device->Backend->Disable(Device);
    Device->Enabled = FALSE;
    Device->Command = 0;
    KeReleaseSpinLock(&Device->HardwareLock, OldIrql);

    if (Device->Directory != NULL)
        MmFreeContiguousMemorySpecifyCache((PVOID)Device->Directory, PAGE_SIZE, MmNonCached);
    if (Device->Scratch != NULL)
        MmFreeContiguousMemorySpecifyCache(Device->Scratch, PAGE_SIZE, MmNonCached);
    if (Device->Table != NULL)
        MmFreeContiguousMemorySpecifyCache((PVOID)Device->Table, Device->AperturePages * sizeof(ULONG), MmNonCached);
    if (Device->GranuleBuffer != NULL)
        ExFreePoolWithTag(Device->GranuleBuffer, TAG_AGP);
    if (Device->Registers != NULL)
        MmUnmapIoSpace(Device->Registers, PAGE_SIZE);
    Device->Directory = NULL;
    Device->Scratch = NULL;
    Device->Table = NULL;
    Device->GranuleBuffer = NULL;
    Device->Registers = NULL;
    ExReleaseFastMutex(&Device->Lock);
}

VOID
AgpRestoreHardware(
    _In_ PAGP_DEVICE Device)
{
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    KeAcquireSpinLock(&Device->HardwareLock, &OldIrql);
    if (Device->Enabled)
    {
        if (!NT_SUCCESS(Device->Backend->Enable(Device)))
            DPRINT1("The chipset did not accept its table after a power change\n");
        if (Device->Command != 0)
            AgpWriteCommand(Device, Device->Command);
    }
    KeReleaseSpinLock(&Device->HardwareLock, OldIrql);
}
