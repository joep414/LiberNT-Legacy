/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display driver finds the AGP bus, and its commands reach AGP memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include <hostrt.h>

KSPIN_LOCK DxgkAdapterGlobalListLock;
LIST_ENTRY DxgkAdapterGlobalListHead;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_SEGMENT Segments[2];
static DXGKRNL_DMA_BUFFER DmaBuffer;
static __attribute__((aligned(PAGE_SIZE))) UCHAR Commands[2 * PAGE_SIZE];
static ULONG ServiceQueries, Flushes, BackingQueries;
static PVOID FlushedAddress;
static ULONG FlushedBytes;
static BOOLEAN HasAgp, BackingCached;

NTSTATUS
DxgkAgpQueryServices(PDXGKRNL_ADAPTER A, PDXGK_AGP_INTERFACE Interface)
{
    HOST_CHECK(A == &Adapter && Interface->Version == DXGK_AGP_INTERFACE_VERSION_1);
    ServiceQueries++;
    return HasAgp ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

VOID
DxgkAgpQueryAperture(PDXGKRNL_ADAPTER A, PPHYSICAL_ADDRESS Base, PULONGLONG Bytes)
{
    HOST_CHECK(A == &Adapter);
    Base->QuadPart = HasAgp ? 0xE0000000LL : 0;
    *Bytes = HasAgp ? 0x4000000 : 0;
}

BOOLEAN
DxgkVidMmBackingIsCpuCached(PDXGKVMM_ALLOCATION Allocation)
{
    HOST_CHECK(Allocation == (PVOID)Segments);
    BackingQueries++;
    return BackingCached;
}

VOID FASTCALL
KeInvalidateRangeAllCaches(PVOID Address, ULONG Length)
{
    Flushes++;
    FlushedAddress = Address;
    FlushedBytes = Length;
}

PPHYSICAL_MEMORY_RANGE NTAPI
MmGetPhysicalMemoryRanges(VOID)
{
    PPHYSICAL_MEMORY_RANGE Ranges = ExAllocatePool(NonPagedPool, 2 * sizeof(*Ranges));

    RtlZeroMemory(Ranges, 2 * sizeof(*Ranges));
    Ranges[0].NumberOfBytes.QuadPart = 0x10000000;
    return Ranges;
}

static VOID
test_services(VOID)
{
    DXGK_AGP_INTERFACE Agp;
    DXGK_DEVICE_INFO Info;

    RtlZeroMemory(&Agp, sizeof(Agp));
    Agp.Size = sizeof(Agp);
    Agp.Version = DXGK_AGP_INTERFACE_VERSION_1;
    HasAgp = TRUE;
    HOST_CHECK(DxgkCbQueryServices(&Adapter, DxgkServicesAgp, (PINTERFACE)&Agp) == STATUS_SUCCESS);
    HOST_CHECK(ServiceQueries == 1);
    HOST_CHECK(DxgkCbGetDeviceInformation(&Adapter, &Info) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Info.AgpApertureBase.QuadPart == 0xE0000000LL && Info.AgpApertureSize == 0x4000000,
                   "the driver learns where the aperture is");
    HOST_CHECK(Info.SystemMemorySize.QuadPart == 0x10000000);

    HasAgp = FALSE;
    HOST_CHECK(DxgkCbQueryServices(&Adapter, DxgkServicesAgp, (PINTERFACE)&Agp) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(DxgkCbGetDeviceInformation(&Adapter, &Info) == STATUS_SUCCESS);
    HOST_CHECK(Info.AgpApertureBase.QuadPart == 0 && Info.AgpApertureSize == 0);
    HOST_CHECK_MSG(Adapter.ReverseCallbackRundownRef.Count == 0, "every callback gives its reference back");
}

static VOID
Submit(DXGKRNL_DMA_BACKING_KIND Kind, ULONG SegmentId, ULONG Expected, PCSTR What)
{
    DmaBuffer.BackingKind = Kind;
    DmaBuffer.SegmentId = SegmentId;
    DmaBuffer.BackingAllocation = Kind == DxgkDmaBackingVidMm ? (PVOID)Segments : NULL;
    Flushes = 0;
    HOST_CHECK(DxgkFlushDmaBufferForSubmission(&DmaBuffer) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Flushes == Expected, "%s: %u flushes", What, Flushes);
    if (Expected != 0)
        HOST_CHECK_MSG(FlushedAddress == Commands + 0x80 && FlushedBytes == 0x1100, "only the commands are flushed");
}

static VOID
test_flush(VOID)
{
    DmaBuffer.OwnerAdapter = &Adapter;
    DmaBuffer.VirtualAddress = Commands;
    DmaBuffer.Capacity = sizeof(Commands);
    DmaBuffer.SubmissionStartOffset = 0x80;
    DmaBuffer.SubmissionEndOffset = 0x1180;

    Submit(DxgkDmaBackingContiguousMemory, 0, 0, "before the segments are known");
    Adapter.Segments = Segments;
    Adapter.SegmentCount = 2;
    Submit(DxgkDmaBackingContiguousMemory, 0, 0, "system memory");
    Submit(DxgkDmaBackingContiguousMemory, 1, 0, "another aperture");
    Submit(DxgkDmaBackingContiguousMemory, 2, 1, "a paging buffer in AGP memory");
    BackingCached = FALSE;
    Submit(DxgkDmaBackingVidMm, 1, 0, "a DMA buffer in another aperture");
    Submit(DxgkDmaBackingVidMm, 2, 0, "a write-combined DMA buffer in AGP memory");
    BackingCached = TRUE;
    Submit(DxgkDmaBackingVidMm, 2, 1, "a cached DMA buffer in AGP memory");
    HOST_CHECK(BackingQueries == 2);
}

int main(void)
{
    KeInitializeSpinLock(&DxgkAdapterGlobalListLock);
    InitializeListHead(&DxgkAdapterGlobalListHead);
    InsertTailList(&DxgkAdapterGlobalListHead, &Adapter.GlobalAdapterListEntry);
    ExInitializeRundownProtection(&Adapter.ReverseCallbackRundownRef);
    Segments[0].Flags.Aperture = 1;
    Segments[1].Flags.Agp = 1;
    test_flush();
    test_services();
    return HOST_CHECK_DONE();
}
