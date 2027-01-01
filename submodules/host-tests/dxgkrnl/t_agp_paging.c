/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AGP pages are mapped by the bus driver and never by the display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/paging.c"
#include "drivers/directx/dxgkrnl/paging_core.c"
#include <hostrt.h>

#define PAGES 128
#define BUFFERS 20
#define OP_BYTES 64
#define APERTURE 1
#define AGP 2
#define AGP_BASE 0xE0000000LL

DPT_BANK g_DxgPresentTrace;
volatile LONG64 DxgkDiagGlobalSequence;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE PagingDevice;
static DXGKRNL_CONTEXT PagingContext;
static DXGKRNL_SEGMENT Segments[2];
static DXGKVMM_ALLOCATION Allocations[2];
static DXGKRNL_DMA_BUFFER DmaBuffers[BUFFERS];
static BOOLEAN BufferHeld[BUFFERS];
static __attribute__((aligned(PAGE_SIZE))) UCHAR Commands[BUFFERS][2 * PAGE_SIZE];
static BOOLEAN Mapped[3][PAGES];
static ULONG FirstCapacity, BufferAllocations, BuffersHeld, Submissions, RefusedSubmission;
static ULONG DriverCalls, Waits, RefusedWait, Signals, Reserved, MappedAtSubmission;
static ULONGLONG RefusedPage;

BOOLEAN NTAPI DxgkAcquireKmdCall(PDXGKRNL_ADAPTER A) { return A == &Adapter; }
VOID NTAPI DxgkReleaseKmdCall(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); }
BOOLEAN NTAPI DxgkAcquireMiniportCallback(PDXGKRNL_ADAPTER A) { return A == &Adapter; }
VOID NTAPI DxgkReleaseMiniportCallback(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); }
VOID NTAPI DxgkEnterSchedulerClass(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); }
VOID NTAPI DxgkLeaveSchedulerClass(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); }
ULONG DxgkVidMmPagingBufferPrivateDataSize(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); return 0; }
VOID NTAPI IoFreeMdl(PMDL Mdl) { HOST_CHECK(Mdl != NULL); }
VOID NTAPI DxgkRetireCompletedDmaBuffers(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); }

VOID
DxgkVidMmNoteApertureOp(PDXGKRNL_ADAPTER A, BOOLEAN Map, ULONG SegmentId, ULONGLONG OffsetInPages,
                        ULONGLONG Pages, HANDLE hAllocation, PVOID Allocation)
{
    (void)A; (void)Map; (void)SegmentId; (void)OffsetInPages; (void)Pages; (void)hAllocation; (void)Allocation;
}

static ULONG
MappedPages(ULONG SegmentId)
{
    ULONG i, Total = 0;

    for (i = 0; i < PAGES; i++)
        Total += Mapped[SegmentId][i];
    return Total;
}

static NTSTATUS
Change(ULONG SegmentId, ULONGLONG Page, ULONGLONG Count, BOOLEAN Map)
{
    ULONGLONG i;

    HOST_CHECK(Count != 0 && Page + Count <= PAGES);
    if (Map && Page == RefusedPage)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (i = Page; i < Page + Count; i++)
    {
        HOST_CHECK_MSG(Mapped[SegmentId][i] != Map, "segment %u page %u changes", SegmentId, (unsigned)i);
        Mapped[SegmentId][i] = Map;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkAgpMap(PDXGKRNL_ADAPTER A, ULONGLONG OffsetInPages, ULONGLONG NumberOfPages, PMDL Mdl)
{
    HOST_CHECK(A == &Adapter && Mdl != NULL);
    return Change(AGP, OffsetInPages, NumberOfPages, TRUE);
}

NTSTATUS
DxgkAgpUnmap(PDXGKRNL_ADAPTER A, ULONGLONG OffsetInPages, ULONGLONG NumberOfPages)
{
    HOST_CHECK(A == &Adapter);
    return Change(AGP, OffsetInPages, NumberOfPages, FALSE);
}

NTSTATUS
DxgkVidMmWaitForTrackedSubmissions(PDXGKVMM_ALLOCATION Allocation, BOOLEAN WritesOnly)
{
    HOST_CHECK((Allocation == &Allocations[0] || Allocation == &Allocations[1]) && !WritesOnly);
    return ++Waits == RefusedWait ? STATUS_IO_TIMEOUT : STATUS_SUCCESS;
}

NTSTATUS NTAPI
DxgkSyncObjectGpuRetireSignal(D3DKMT_HANDLE SyncObject, UINT64 Value)
{
    HOST_CHECK(SyncObject == 0x40 && Value == 7);
    Signals++;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkAllocateDmaBufferWithPrivateData(PDXGKRNL_ADAPTER A, ULONG Bytes, ULONG PrivateBytes, PDXGKRNL_DMA_BUFFER *Out)
{
    ULONG Index;

    (void)A; (void)Bytes; (void)PrivateBytes;
    for (Index = 0; BufferHeld[Index]; Index++)
        HOST_CHECK(Index + 1 < RTL_NUMBER_OF(DmaBuffers));
    BufferHeld[Index] = TRUE;
    BuffersHeld++;
    RtlZeroMemory(&DmaBuffers[Index], sizeof(DmaBuffers[Index]));
    DmaBuffers[Index].BackingKind = DxgkDmaBackingContiguousMemory;
    DmaBuffers[Index].VirtualAddress = Commands[Index];
    DmaBuffers[Index].Capacity = BufferAllocations++ == 0 ? FirstCapacity : sizeof(Commands[Index]);
    *Out = &DmaBuffers[Index];
    return STATUS_SUCCESS;
}

VOID NTAPI DxgkFreeDmaBuffer(PDXGKRNL_DMA_BUFFER Buffer)
{
    const SIZE_T Index = Buffer - DmaBuffers;

    HOST_CHECK(Index < RTL_NUMBER_OF(DmaBuffers) && BufferHeld[Index]);
    if (Buffer->PagingPoolOwned)
    {
        InsertTailList(&Adapter.PagingBufferPoolList, &Buffer->CacheListEntry);
        return;
    }
    BufferHeld[Index] = FALSE;
    BuffersHeld--;
}

NTSTATUS
DxgkVidMmReserveApertureRange(PDXGKRNL_ADAPTER A, ULONG SegmentId, PVOID Address, ULONG Bytes, ULONG Alignment,
                              ULONGLONG Cookie, PULONGLONG Offset, PMDL *Mdl)
{
    static MDL BufferMdl;

    HOST_CHECK(A == &Adapter && SegmentId == AGP && Address != NULL && Alignment == PAGE_SIZE && Cookie != 0);
    *Offset = (ULONGLONG)(Reserved * 4 + 8) * PAGE_SIZE;
    HOST_CHECK(Bytes <= 4 * PAGE_SIZE);
    Reserved++;
    *Mdl = &BufferMdl;
    return STATUS_SUCCESS;
}

VOID
DxgkVidMmReleaseSegmentRange(PDXGKRNL_ADAPTER A, ULONG SegmentId, ULONGLONG Cookie)
{
    const DXGKRNL_DMA_BUFFER *Buffer = (const DXGKRNL_DMA_BUFFER *)(ULONG_PTR)Cookie;
    ULONGLONG Page = (Buffer->SegmentAddress.QuadPart - AGP_BASE) / PAGE_SIZE;

    HOST_CHECK(A == &Adapter && SegmentId == AGP);
    HOST_CHECK_MSG(Page < PAGES && !Mapped[AGP][Page], "a range is given back only when nothing is mapped there");
    Reserved--;
}

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONG_PTR)Address;
    return Physical;
}

NTSTATUS
VidSchSubmitCommandTracked(PDXGKRNL_ADAPTER A, ULONG Node, ULONG Engine, PDXGKRNL_DMA_BUFFER Buffer,
                           const VOID *PrivateData, ULONG PrivateDataSize, const DXGK_ALLOCATIONLIST *AllocationList,
                           ULONG AllocationCount, const D3DDDI_PATCHLOCATIONLIST *Patches, ULONG PatchCount,
                           HANDLE MiniportDevice, HANDLE MiniportContext, LONG Priority,
                           const DXGKRNL_TRACK_DMA_ARGS *Track, ULONG Flags, ULONG Source, PULONG FenceId)
{
    (void)A; (void)Node; (void)Engine; (void)PrivateData; (void)PrivateDataSize; (void)AllocationList;
    (void)AllocationCount; (void)Patches; (void)PatchCount; (void)MiniportDevice; (void)MiniportContext;
    (void)Priority; (void)Track; (void)Flags; (void)Source;
    MappedAtSubmission = MappedPages(AGP);
    if (Submissions + 1 == RefusedSubmission)
        return STATUS_INSUFFICIENT_RESOURCES;
    DxgkFreeDmaBuffer(Buffer);
    *FenceId = ++Submissions;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY BuildPagingBuffer(HANDLE Context, DXGKARG_BUILDPAGINGBUFFER *Args)
{
    const BOOLEAN Map = Args->Operation == DXGK_OPERATION_MAP_APERTURE_SEGMENT;

    HOST_CHECK(Context == &Miniport);
    HOST_CHECK(Map || Args->Operation == DXGK_OPERATION_UNMAP_APERTURE_SEGMENT);
    DriverCalls++;
    HOST_CHECK_MSG((Map ? Args->MapApertureSegment.SegmentId : Args->UnmapApertureSegment.SegmentId) == APERTURE,
                   "the display driver is not asked to change AGP pages");
    if (Args->pDmaBuffer != NULL)
    {
        if (Args->DmaSize < OP_BYTES)
            return STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
        Args->pDmaBuffer = (PUCHAR)Args->pDmaBuffer + OP_BYTES;
    }
    if (Map)
        return Change(APERTURE, Args->MapApertureSegment.OffsetInPages, Args->MapApertureSegment.NumberOfPages, TRUE);
    return Change(APERTURE, Args->UnmapApertureSegment.OffsetInPages, Args->UnmapApertureSegment.NumberOfPages, FALSE);
}

static void Reset(void)
{
    RtlZeroMemory(Mapped, sizeof(Mapped));
    FirstCapacity = sizeof(Commands[0]);
    BufferAllocations = Submissions = RefusedSubmission = DriverCalls = Waits = RefusedWait = Signals = 0;
    MappedAtSubmission = 0;
    RefusedPage = PAGES;
    HOST_CHECK(BuffersHeld == 0 && Reserved == 0);
}

static NTSTATUS Run(BOOLEAN Batch, const DXGKRNL_PAGING_OP *Ops, ULONG Count, D3DKMT_HANDLE Signal)
{
    ULONG FenceId = 99;
    BOOLEAN Queued = FALSE;
    NTSTATUS Status;

    if (!Batch)
        Status = DxgkPagingExecute(&Adapter, NULL, Ops, Signal, Signal ? 7 : 0, &FenceId);
    else
        Status = DxgkPagingExecuteBatch(&Adapter, NULL, Ops, Count, NULL, 0, Signal, Signal ? 7 : 0, NULL, &FenceId, &Queued);
    HOST_CHECK(FenceId == (NT_SUCCESS(Status) ? Submissions : 0));
    HOST_CHECK(!Batch || Queued == (NT_SUCCESS(Status) && Submissions != 0));
    HOST_CHECK(BuffersHeld == 0);
    return Status;
}

static void test_alone(void)
{
    static MDL Mdl;
    DXGKRNL_PAGING_OP Map[2], Unmap[2];
    ULONG i;
    BOOLEAN Batch;

    RtlZeroMemory(Map, sizeof(Map));
    RtlZeroMemory(Unmap, sizeof(Unmap));
    for (i = 0; i < 2; i++)
    {
        Map[i].Type = DxgkPagingOpMapAperture;
        Map[i].DestinationSegmentId = AGP;
        Map[i].OffsetInPages = i * 4;
        Map[i].NumberOfPages = 3;
        Map[i].SourceMdl = &Mdl;
        Map[i].Allocation = &Allocations[i];
        Unmap[i] = Map[i];
        Unmap[i].Type = DxgkPagingOpUnmapAperture;
        Unmap[i].SourceMdl = NULL;
    }

    for (Batch = FALSE; Batch <= TRUE; Batch++)
    {
        Reset();
        HOST_CHECK(Run(Batch, Map, 1, 0) == STATUS_SUCCESS);
        HOST_CHECK(Submissions == 0 && MappedPages(AGP) == 3 && Mapped[AGP][0]);
        HOST_CHECK_MSG(Waits == 0, "a map waits for nothing");
        RefusedWait = 1;
        HOST_CHECK(Run(Batch, Unmap, 1, 0) == STATUS_GRAPHICS_ALLOCATION_BUSY);
        HOST_CHECK_MSG(MappedPages(AGP) == 3, "pages the card still uses stay mapped");
        HOST_CHECK(Run(Batch, Unmap, 1, 0) == STATUS_SUCCESS);
        HOST_CHECK(Waits == 2 && MappedPages(AGP) == 0 && Submissions == 0);
        HOST_CHECK(Run(Batch, Map, 1, 0x40) == STATUS_SUCCESS);
        HOST_CHECK(Signals == 1 && MappedPages(AGP) == 3);
        HOST_CHECK(Run(Batch, Unmap, 1, 0x40) == STATUS_SUCCESS);
        HOST_CHECK(Signals == 2 && MappedPages(AGP) == 0);
        RefusedPage = 0;
        HOST_CHECK(Run(Batch, Map, 1, 0x40) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(Signals == 2 && MappedPages(AGP) == 0);
        HOST_CHECK(DriverCalls == 0);
    }

    Reset();
    RefusedPage = Map[1].OffsetInPages;
    HOST_CHECK(Run(TRUE, Map, 2, 0) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(MappedPages(AGP) == 0, "the first map is undone when the second is refused");
    RefusedPage = PAGES;
    HOST_CHECK(Run(TRUE, Map, 2, 0) == STATUS_SUCCESS);
    HOST_CHECK(MappedPages(AGP) == 6);
    RefusedWait = 2;
    HOST_CHECK(Run(TRUE, Unmap, 2, 0) == STATUS_GRAPHICS_ALLOCATION_BUSY);
    HOST_CHECK_MSG(MappedPages(AGP) == 6, "no page is unmapped while one of them is busy");
    HOST_CHECK(Run(TRUE, Unmap, 2, 0) == STATUS_SUCCESS);
    HOST_CHECK(MappedPages(AGP) == 0 && DriverCalls == 0);
}

static void test_mixed(void)
{
    static MDL Mdl;
    DXGKRNL_PAGING_OP Map[2], Unmap[2];
    ULONG i;

    RtlZeroMemory(Map, sizeof(Map));
    for (i = 0; i < 2; i++)
    {
        Map[i].Type = DxgkPagingOpMapAperture;
        Map[i].DestinationSegmentId = i == 0 ? AGP : APERTURE;
        Map[i].OffsetInPages = 5;
        Map[i].NumberOfPages = 2;
        Map[i].SourceMdl = &Mdl;
        Map[i].Allocation = &Allocations[i];
        Unmap[i] = Map[i];
        Unmap[i].Type = DxgkPagingOpUnmapAperture;
        Unmap[i].SourceMdl = NULL;
    }

    Reset();
    FirstCapacity = 0;
    HOST_CHECK(Run(TRUE, Map, 2, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(BufferAllocations == 2, "a larger buffer is used");
    HOST_CHECK(Submissions == 1 && MappedAtSubmission == 2);
    HOST_CHECK(MappedPages(AGP) == 2 && MappedPages(APERTURE) == 2);
    HOST_CHECK(Run(TRUE, Unmap, 2, 0) == STATUS_SUCCESS);
    HOST_CHECK(Submissions == 2 && Waits == 1);
    HOST_CHECK_MSG(MappedAtSubmission == 2, "AGP pages go once nothing can fail");
    HOST_CHECK(MappedPages(AGP) == 0 && MappedPages(APERTURE) == 0);

    Reset();
    RefusedSubmission = 1;
    HOST_CHECK(Run(TRUE, Map, 2, 0) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(MappedPages(AGP) == 0 && MappedPages(APERTURE) == 0);
    RefusedSubmission = 0;
    HOST_CHECK(Run(TRUE, Map, 2, 0) == STATUS_SUCCESS);
    RefusedSubmission = 2;
    HOST_CHECK(Run(TRUE, Unmap, 2, 0) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(MappedPages(AGP) == 2, "a refused unmap leaves the AGP pages");
}

static void test_buffers(void)
{
    ULONG Pass;

    for (Pass = 0; Pass < 3; Pass++)
    {
        Reset();
        Segments[0].PagingBufferSegmentId = AGP;
        Adapter.MiniportDeviceStopped = FALSE;
        if (Pass == 2)
            RefusedPage = 12;
        HOST_CHECK(DxgkPagingInitializeAperturePool(&Adapter) == STATUS_SUCCESS);
        HOST_CHECK(DriverCalls == 0);
        if (Pass == 2)
        {
            HOST_CHECK(Adapter.PagingApertureReady == 0);
        }
        else
        {
            HOST_CHECK(Adapter.PagingApertureReady == 1 && Adapter.PagingAperturePoolCount == DXGKP_PAGING_APERTURE_BUFFERS);
            HOST_CHECK(MappedPages(AGP) == DXGKP_PAGING_APERTURE_BUFFERS * sizeof(Commands[0]) / PAGE_SIZE);
            Adapter.MiniportDeviceStopped = TRUE;
            if (Pass == 0)
            {
                DxgkPagingReleaseAperturePool(&Adapter);
            }
            else
            {
                Adapter.PagingApertureReady = 0;
                DxgkPagingDiscardAperturePool(&Adapter);
            }
        }
        HOST_CHECK_MSG(MappedPages(AGP) == 0, "pass %u leaves %u pages of paging buffers mapped", Pass, MappedPages(AGP));
        HOST_CHECK(Adapter.PagingAperturePoolCount == 0 && Reserved == 0 && BuffersHeld == 0 && DriverCalls == 0);
    }
    Adapter.MiniportDeviceStopped = FALSE;
    Segments[0].PagingBufferSegmentId = 0;
}

int main(void)
{
    Miniport.InitData.s.DxgkDdiBuildPagingBuffer = BuildPagingBuffer;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Miniport;
    Adapter.MiniportCallbacksValid = 1;
    PagingContext.hMiniportContext = &PagingContext;
    Adapter.PagingSystemContext = &PagingContext;
    Adapter.PagingSystemDevice = &PagingDevice;
    InitializeListHead(&Adapter.PagingBufferPoolList);
    KeInitializeSpinLock(&Adapter.PagingBufferPoolLock);
    Segments[0].SegmentId = APERTURE;
    Segments[0].Flags.Aperture = 1;
    Segments[1].SegmentId = AGP;
    Segments[1].Flags.Agp = 1;
    Segments[1].BaseAddress.QuadPart = AGP_BASE;
    Adapter.Segments = Segments;
    Adapter.SegmentCount = 2;

    test_alone();
    test_mixed();
    test_buffers();
    return HOST_CHECK_DONE();
}
