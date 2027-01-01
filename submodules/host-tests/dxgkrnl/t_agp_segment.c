/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The AGP memory segment of a display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>
#include <setjmp.h>

#define APERTURE_BASE 0xE0000000LL
#define APERTURE_BYTES 0x3F00000ULL
#define PAGES 64
#define BYTES (3 * PAGE_SIZE)

VOID DxgkGpuVaReapRetiredPageTables(PDXGKRNL_ADAPTER A, BOOLEAN Force) { (void)A; (void)Force; }

DPT_BANK g_DxgPresentTrace;
volatile LONG64 DxgkDiagGlobalSequence;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGK_SEGMENTDESCRIPTOR3 Layout[3];
static ULONG LayoutCount, QueryType, Queries, Claims;
static BOOLEAN HasAgp, Mapped[PAGES];
static ULONG RangeFlushes, FullFlushes, DriverCalls, Releases;
static PVOID FlushedAddress;
static SIZE_T FlushedBytes;
static MEMORY_CACHING_TYPE BackingType;
static ULONG BackingRequests, Dummies;
static jmp_buf BackingSeen;
static __attribute__((aligned(PAGE_SIZE))) UCHAR Memory[BYTES];
static MDL UserMdl;

VOID
DxgkAgpQueryAperture(PDXGKRNL_ADAPTER A, PPHYSICAL_ADDRESS Base, PULONGLONG Bytes)
{
    HOST_CHECK(A == &Adapter);
    Base->QuadPart = HasAgp ? APERTURE_BASE : 0;
    *Bytes = HasAgp ? APERTURE_BYTES : 0;
}

NTSTATUS
DxgkAgpClaimSegment(PDXGKRNL_ADAPTER A, PPHYSICAL_ADDRESS Base, PULONGLONG Bytes)
{
    HOST_CHECK(A == &Adapter);
    if (!HasAgp || Claims++ != 0)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Base->QuadPart = APERTURE_BASE;
    *Bytes = APERTURE_BYTES;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkAgpUnmap(PDXGKRNL_ADAPTER A, ULONGLONG Offset, ULONGLONG Count)
{
    ULONGLONG i;

    HOST_CHECK(A == &Adapter && Count != 0 && Offset + Count <= PAGES);
    for (i = Offset; i < Offset + Count; i++)
    {
        HOST_CHECK(Mapped[i]);
        Mapped[i] = FALSE;
    }
    return STATUS_SUCCESS;
}

VOID FASTCALL
KeInvalidateRangeAllCaches(PVOID Address, ULONG Length)
{
    RangeFlushes++;
    FlushedAddress = Address;
    FlushedBytes = Length;
}

BOOLEAN NTAPI
KeInvalidateAllCaches(VOID)
{
    FullFlushes++;
    return TRUE;
}

PMDL NTAPI
MmAllocatePagesForMdlEx(PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Skip, SIZE_T Bytes,
                        MEMORY_CACHING_TYPE CacheType, ULONG Flags)
{
    (void)Low; (void)High; (void)Skip; (void)Bytes; (void)Flags;
    BackingRequests++;
    BackingType = CacheType;
    longjmp(BackingSeen, 1);
}

static BOOLEAN DummyHeld[2];

PVOID NTAPI
MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High,
                                       PHYSICAL_ADDRESS Boundary, MEMORY_CACHING_TYPE CacheType)
{
    static __attribute__((aligned(PAGE_SIZE))) UCHAR Page[2][PAGE_SIZE];
    ULONG i;

    (void)Low; (void)High; (void)Boundary; (void)CacheType;
    HOST_CHECK(Bytes == PAGE_SIZE);
    for (i = 0; i < 2; i++)
    {
        if (!DummyHeld[i])
        {
            DummyHeld[i] = TRUE;
            Dummies++;
            return Page[i];
        }
    }
    return NULL;
}

VOID NTAPI
MmFreeContiguousMemory(PVOID Address)
{
    HOST_CHECK(Address != NULL && Dummies != 0);
    Dummies--;
    DummyHeld[0] = DummyHeld[1] = FALSE;
}

VOID NTAPI
MmFreeContiguousMemorySpecifyCache(PVOID Address, SIZE_T Bytes, MEMORY_CACHING_TYPE CacheType)
{
    HOST_CHECK(Address == Memory && Bytes == BYTES && CacheType == MmWriteCombined);
}

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONG_PTR)Address;
    return Physical;
}

BOOLEAN DxgkAcquireMiniportCallback(PDXGKRNL_ADAPTER A) { return A == &Adapter; }
VOID DxgkReleaseMiniportCallback(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); }
VOID NTAPI DxgkEnterSchedulerClass(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); }
VOID NTAPI DxgkLeaveSchedulerClass(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); }
BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER A) { return A == &Adapter; }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); }

BOOLEAN DxgkPagingSyncPlacement(PDXGKVMM_ALLOCATION Allocation) { return Allocation->Adapter == &Adapter; }
VOID NTAPI DxgkRetireCompletedDmaBuffers(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); }

static NTSTATUS APIENTRY
BuildPagingBuffer(HANDLE Context, DXGKARG_BUILDPAGINGBUFFER *Args)
{
    HOST_CHECK(Context == &Miniport && Args->Operation == DXGK_OPERATION_UNMAP_APERTURE_SEGMENT);
    DriverCalls++;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
QueryAdapterInfo(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_QUERYADAPTERINFO Query)
{
    const DXGK_QUERYSEGMENTIN *In = Query->pInputData;
    ULONG i;

    HOST_CHECK(Context == &Miniport);
    if (Query->Type != QueryType)
        return STATUS_NOT_SUPPORTED;
    Queries++;
    if (Query->Type != DXGKQAITYPE_QUERYSEGMENT4)
    {
        HOST_CHECK(Query->InputDataSize == sizeof(*In));
        HOST_CHECK_MSG(In->AgpApertureBase.QuadPart == (HasAgp ? APERTURE_BASE : 0), "the driver sees the aperture");
        HOST_CHECK(In->AgpApertureSize.QuadPart == (HasAgp ? (LONGLONG)APERTURE_BYTES : 0));
        HOST_CHECK(In->AgpFlags.Value == (HasAgp ? 2u : 0u));
    }
    if (Query->Type == DXGKQAITYPE_QUERYSEGMENT4)
    {
        DXGK_QUERYSEGMENTOUT4 *Out = Query->pOutputData;

        if (Out->pSegmentDescriptor != NULL)
        {
            for (i = 0; i < LayoutCount; i++)
            {
                DXGK_SEGMENTDESCRIPTOR4 *Desc = (PVOID)(Out->pSegmentDescriptor + i * Out->SegmentDescriptorStride);

                Desc->Flags = Layout[i].Flags;
                Desc->Size = Layout[i].Size;
                Desc->CommitLimit = Layout[i].CommitLimit;
            }
        }
        Out->NbSegment = LayoutCount;
    }
    else if (Query->Type == DXGKQAITYPE_QUERYSEGMENT3)
    {
        DXGK_QUERYSEGMENTOUT3 *Out = Query->pOutputData;

        if (Out->pSegmentDescriptor != NULL)
            RtlCopyMemory(Out->pSegmentDescriptor, Layout, LayoutCount * sizeof(Layout[0]));
        Out->NbSegment = LayoutCount;
    }
    else
    {
        DXGK_QUERYSEGMENTOUT *Out = Query->pOutputData;

        if (Out->pSegmentDescriptor != NULL)
        {
            for (i = 0; i < LayoutCount; i++)
            {
                Out->pSegmentDescriptor[i].Flags = Layout[i].Flags;
                Out->pSegmentDescriptor[i].BaseAddress = Layout[i].BaseAddress;
                Out->pSegmentDescriptor[i].Size = Layout[i].Size;
                Out->pSegmentDescriptor[i].CommitLimit = Layout[i].CommitLimit;
            }
        }
        Out->NbSegment = LayoutCount;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
ReleasePlacement(PVOID Handle, ULONG Segment, ULONGLONG Cookie)
{
    ULONG i;

    (void)Handle; (void)Cookie;
    HOST_CHECK(Segment == 1);
    for (i = 0; i < PAGES; i++)
        HOST_CHECK_MSG(!Mapped[i], "the place of an allocation is free only after its pages are unmapped");
    Releases++;
    return STATUS_SUCCESS;
}

static VOID NTAPI Stop(PVOID Handle) { (void)Handle; }

static VOID
Reset(ULONG Type, ULONG Version)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    RtlZeroMemory(Layout, sizeof(Layout));
    RtlZeroMemory(Mapped, sizeof(Mapped));
    HasAgp = TRUE;
    Claims = Queries = DriverCalls = Releases = 0;
    QueryType = Type;
    LayoutCount = 2;
    Layout[0].BaseAddress.QuadPart = 0xD0000000LL;
    Layout[0].Size = 0x1000000;
    Layout[0].Flags.CpuVisible = 1;
    Layout[1].BaseAddress.QuadPart = 0x12345000;
    Layout[1].Size = 0x1000;
    Layout[1].CommitLimit = 0x2000000;
    Layout[1].Flags.Agp = 1;

    Miniport.InitData.s.Version = Version;
    Miniport.InitData.s.DxgkDdiQueryAdapterInfo = QueryAdapterInfo;
    Miniport.InitData.s.DxgkDdiCreateAllocation = (PVOID)(ULONG_PTR)1;
    Miniport.InitData.s.DxgkDdiBuildPagingBuffer = BuildPagingBuffer;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Miniport;
    KeInitializeEvent(&Adapter.VidMmDestroyWorkersDrainedEvent, NotificationEvent, TRUE);
    ExInitializeFastMutex(&Adapter.RetiredBackingLock);
    InitializeListHead(&Adapter.RetiredBackingListHead);
    Adapter.Mms2VidMmValid = 1;
    Adapter.Mms2VidMmInterface.ReleasePlacement = ReleasePlacement;
    Adapter.Mms2VidMmInterface.Stop = Stop;
}

static VOID
Refused(PCSTR Why)
{
    HOST_CHECK_MSG(DxgkVidMmInitializeAdapter(&Adapter) == STATUS_DEVICE_CONFIGURATION_ERROR, "%s", Why);
    HOST_CHECK(Adapter.Segments == NULL && Adapter.SegmentCount == 0 && Dummies == 0);
}

static VOID
test_descriptor(VOID)
{
    static const struct { ULONG Type, Version; } Levels[] =
    {
        { DXGKQAITYPE_QUERYSEGMENT, DXGKDDI_INTERFACE_VERSION_VISTA_SP1 },
        { DXGKQAITYPE_QUERYSEGMENT, DXGKDDI_INTERFACE_VERSION_WIN7 },
        { DXGKQAITYPE_QUERYSEGMENT3, DXGKDDI_INTERFACE_VERSION_WIN8 },
    };
    PDXGKRNL_SEGMENT Segment;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Levels); i++)
    {
        Reset(Levels[i].Type, Levels[i].Version);
        HOST_CHECK_MSG(DxgkVidMmInitializeAdapter(&Adapter) == STATUS_SUCCESS, "level %u: an AGP segment is accepted", i);
        HOST_CHECK(Queries == 2);
        if (Adapter.Segments == NULL)
            continue;
        Segment = &((PDXGKRNL_SEGMENT)Adapter.Segments)[1];
        HOST_CHECK(Segment->Flags.Value == 2);
        HOST_CHECK_MSG(Segment->BaseAddress.QuadPart == APERTURE_BASE, "the segment lies where the aperture is");
        HOST_CHECK_MSG(Segment->Size == APERTURE_BYTES, "the segment takes the whole free aperture");
        HOST_CHECK(Segment->CommitLimit == 0x2000000);
        HOST_CHECK(((PDXGKRNL_SEGMENT)Adapter.Segments)[0].BaseAddress.QuadPart == 0xD0000000LL);
        HOST_CHECK(((PDXGKRNL_SEGMENT)Adapter.Segments)[0].Size == 0x1000000);
        DxgkVidMmTeardownAdapter(&Adapter);
    }

    Reset(DXGKQAITYPE_QUERYSEGMENT, DXGKDDI_INTERFACE_VERSION_VISTA_SP1);
    Layout[1].Size = 0;
    Layout[1].CommitLimit = 0x10000000;
    HOST_CHECK_MSG(DxgkVidMmInitializeAdapter(&Adapter) == STATUS_SUCCESS, "the size a driver names is not used");
    if (Adapter.Segments != NULL)
    {
        HOST_CHECK(((PDXGKRNL_SEGMENT)Adapter.Segments)[1].CommitLimit == APERTURE_BYTES);
        DxgkVidMmTeardownAdapter(&Adapter);
    }

    Reset(DXGKQAITYPE_QUERYSEGMENT, DXGKDDI_INTERFACE_VERSION_VISTA_SP1);
    HasAgp = FALSE;
    Refused("an AGP segment needs an AGP bus");
    Reset(DXGKQAITYPE_QUERYSEGMENT, DXGKDDI_INTERFACE_VERSION_VISTA_SP1);
    Layout[1].Flags.CpuVisible = 1;
    Refused("an AGP segment has no other flag");
    HOST_CHECK(Claims == 0);
    Reset(DXGKQAITYPE_QUERYSEGMENT, DXGKDDI_INTERFACE_VERSION_VISTA_SP1);
    Layout[2] = Layout[1];
    LayoutCount = 3;
    Refused("only one AGP segment may exist");
    Reset(DXGKQAITYPE_QUERYSEGMENT4, DXGKDDI_INTERFACE_VERSION_WDDM2_0);
    Layout[1].Size = 0x4000000;
    Refused("WDDM 2 has no AGP segments");
    HOST_CHECK(Claims == 0);
}

static DXGKRNL_SEGMENT Segments[2];

static PDXGKVMM_ALLOCATION
Resident(ULONG SegmentId)
{
    PDXGKVMM_ALLOCATION Allocation = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Allocation), TAG_VIDMM_ALLOC);
    ULONG i;

    RtlZeroMemory(Allocation, sizeof(*Allocation));
    Allocation->Adapter = &Adapter;
    Allocation->Size = BYTES;
    Allocation->SystemMemory = Memory;
    Allocation->SegmentId = SegmentId;
    Allocation->SegmentOffset = 5 * PAGE_SIZE;
    Allocation->Resident = TRUE;
    Allocation->ApertureMapped = TRUE;
    Allocation->SysMemContiguousWc = TRUE;
    KeInitializeMutex(&Allocation->ResidencyLock, 0);
    KeInitializeMutex(&Allocation->UserModeLock, 0);
    InitializeListHead(&Allocation->DeviceEntry);
    InitializeListHead(&Allocation->GlobalAllocationEntry);
    InitializeListHead(&Allocation->HandleHashEntry);
    InitializeListHead(&Allocation->ResidencyBudgetChargeList);
    InitializeListHead(&Allocation->ResidencyReferenceList);
    InitializeListHead(&Allocation->ResourceEntry);
    InitializeListHead(&Allocation->SegmentEntry);
    InitializeListHead(&Allocation->SharedBackingEntry);
    InitializeListHead(&Allocation->TrackedSubmissions);
    InitializeListHead(&Allocation->UserModeMappingGlobalEntry);
    InitializeListHead(&Allocation->UserModeMappingList);
    if (SegmentId == 2)
    {
        for (i = 5; i < 8; i++)
            Mapped[i] = TRUE;
    }
    RangeFlushes = FullFlushes = DriverCalls = Releases = 0;
    return Allocation;
}

static ULONG
MappedPages(VOID)
{
    ULONG i, Count = 0;

    for (i = 0; i < PAGES; i++)
        Count += Mapped[i];
    return Count;
}

static VOID
Prepare(VOID)
{
    Reset(DXGKQAITYPE_QUERYSEGMENT, DXGKDDI_INTERFACE_VERSION_VISTA_SP1);
    RtlZeroMemory(Segments, sizeof(Segments));
    Segments[0].SegmentId = 1;
    Segments[0].Flags.Aperture = 1;
    Segments[0].DummyPageVa = Memory;
    Segments[1].SegmentId = 2;
    Segments[1].Flags.Agp = 1;
    Segments[1].BaseAddress.QuadPart = APERTURE_BASE;
    Segments[1].Size = APERTURE_BYTES;
    Segments[1].DummyPageVa = Memory;
    ExInitializeFastMutex(&Segments[0].Lock);
    ExInitializeFastMutex(&Segments[1].Lock);
    InitializeListHead(&Segments[0].AllocationList);
    InitializeListHead(&Segments[1].AllocationList);
    Adapter.Segments = Segments;
    Adapter.SegmentCount = 2;
}

static VOID
test_mapping(VOID)
{
    PDXGKVMM_ALLOCATION Allocation;
    DXGKRNL_PAGING_OP Op;

    Prepare();
    Allocation = Resident(2);
    HOST_CHECK(DxgkpVidMmFillAperturePagingOperation(Allocation, FALSE, &Op) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Op.Allocation == Allocation, "a paging operation names its allocation");
    HOST_CHECK(DxgkpVidMmReleaseApertureMapping(Allocation, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(MappedPages() == 0 && DriverCalls == 0 && !Allocation->ApertureMapped);

    Allocation = Resident(2);
    Adapter.MiniportDeviceContext = NULL;
    HOST_CHECK_MSG(DxgkpVidMmReleaseApertureMapping(Allocation, FALSE) == STATUS_SUCCESS, "no driver is needed");
    HOST_CHECK(MappedPages() == 0 && !Allocation->ApertureMapped);
    Adapter.MiniportDeviceContext = &Miniport;

    Allocation = Resident(1);
    HOST_CHECK(DxgkpVidMmReleaseApertureMapping(Allocation, FALSE) == STATUS_SUCCESS);
    HOST_CHECK_MSG(DriverCalls == 1, "the driver owns its other apertures");

    Allocation = Resident(2);
    DxgkpVidMmForgetApertureMapping(Allocation);
    HOST_CHECK_MSG(MappedPages() == 0 && !Allocation->ApertureMapped, "a GPU reset does not clear the AGP table");
    HOST_CHECK(DriverCalls == 0);
    DxgkpVidMmForgetApertureMapping(Allocation);

    Allocation = Resident(2);
    Adapter.VidMmBackingCount = 1;
    Allocation->Destroying = 1;
    ExAcquireFastMutex(&Segments[1].Lock);
    DxgkpVidMmInsertSegmentEntryLocked(&Segments[1], Allocation);
    ExReleaseFastMutex(&Segments[1].Lock);
    DxgkpVidMmFinalizeAllocation(Allocation);
    HOST_CHECK_MSG(MappedPages() == 0 && Releases == 1, "a destroyed allocation leaves no page in the table");
    HOST_CHECK(DriverCalls == 0);
}

static VOID
Clean(PDXGKVMM_ALLOCATION Allocation, ULONG Range, ULONG Full, PCSTR What)
{
    ULONG Pass;

    for (Pass = 0; Pass < 2; Pass++)
    {
        RangeFlushes = FullFlushes = 0;
        FlushedAddress = NULL;
        FlushedBytes = 0;
        if (Pass == 0)
            HOST_CHECK(DxgkpVidMmCleanAllocationForSubmissionLockedImpl(Allocation, &Adapter) == STATUS_SUCCESS);
        else
            HOST_CHECK(DxgkVidMmInvalidateReferencedAllocationCache(Allocation, PAGE_SIZE, PAGE_SIZE) == STATUS_SUCCESS);
        HOST_CHECK_MSG(RangeFlushes == Range && FullFlushes == Full, "%s, pass %u: %u range and %u full flushes",
                       What, Pass, RangeFlushes, FullFlushes);
        if (Range != 0)
        {
            HOST_CHECK(FlushedAddress == Memory + (Pass == 0 ? 0 : PAGE_SIZE));
            HOST_CHECK(FlushedBytes == (Pass == 0 ? BYTES : PAGE_SIZE));
        }
    }
}

static VOID
test_cache(VOID)
{
    PDXGKVMM_ALLOCATION Allocation;
    static PDXGKVMM_ALLOCATION Backing;

    Prepare();
    Allocation = Resident(2);
    Clean(Allocation, 0, 0, "write-combined contiguous memory");
    Allocation->SysMemContiguousWc = FALSE;
    Clean(Allocation, 1, 0, "cached pool");
    Allocation->SysMemPagesMdl = &UserMdl;
    Clean(Allocation, 0, 0, "write-combined pages");
    Allocation->Cached = TRUE;
    Clean(Allocation, 1, 0, "cached pages");
    Allocation->Cached = FALSE;
    Allocation->SysMemPagesMdl = NULL;
    Allocation->SysMemMdl = &UserMdl;
    Clean(Allocation, 0, 1, "memory of the program");

    BackingRequests = 0;
    if (setjmp(BackingSeen) == 0)
        (void)DxgkVidMmCreateDmaBufferBacking(&Adapter, PAGE_SIZE, 2, &Backing);
    HOST_CHECK_MSG(BackingRequests != 0 && BackingType == MmWriteCombined, "commands in AGP memory are write-combined");
    BackingRequests = 0;
    if (setjmp(BackingSeen) == 0)
        (void)DxgkVidMmCreateDmaBufferBacking(&Adapter, PAGE_SIZE, 1, &Backing);
    HOST_CHECK_MSG(BackingRequests != 0 && BackingType == MmCached, "commands elsewhere stay cached");
}

int main(void)
{
    DxgkpVidMmEnsureGlobalsInitialized();
    test_descriptor();
    test_mapping();
    test_cache();
    return HOST_CHECK_DONE();
}
