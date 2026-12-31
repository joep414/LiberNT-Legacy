/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A picture kept in video memory that is system memory takes only spare room and never moves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

#define PICTURE (4 * PAGE_SIZE)

static DECLSPEC_ALIGN(4096) UCHAR Video[PICTURE], System[PICTURE];
static DXGKRNL_SEGMENT Segments[2];
static ULONGLONG Used[2];

BOOLEAN DxgkSubmissionResidencyPinIsHeld(volatile const LONG *PinCount) { return *PinCount != 0; }
PETHREAD NTAPI PsGetCurrentThread(VOID) { return (PETHREAD)(ULONG_PTR)0x1000; }
VOID FASTCALL KeInvalidateRangeAllCaches(PVOID BaseAddress, ULONG Length) { (void)BaseAddress; (void)Length; }
BOOLEAN DxgkRefreshAllocationMappings(PDXGKRNL_ADAPTER Adapter, PDXGKVMM_ALLOCATION Allocation, BOOLEAN Flush) { (void)Adapter; (void)Allocation; (void)Flush; return TRUE; }
ULONG DxgkPresentGetScanoutPinCount(PDXGKRNL_ADAPTER Adapter, PDXGKVMM_ALLOCATION Allocation) { (void)Adapter; (void)Allocation; return 0; }
PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID BaseAddress) { PHYSICAL_ADDRESS A; A.QuadPart = (LONGLONG)(ULONG_PTR)BaseAddress; return A; }

static NTSTATUS NTAPI
QuerySegmentStatus(PVOID VidMm, ULONG Index, PDXGMMS2_VIDMM_SEGMENT_STATUS_V1 Status)
{
    (void)VidMm;
    HOST_CHECK(Index < 2);
    Status->UsedSize = Used[Index];
    Status->PlacementCount = 1;
    return STATUS_SUCCESS;
}

static PDXGKRNL_ADAPTER
Setup(ULONG SegmentCount, ULONGLONG Size)
{
    PDXGKRNL_ADAPTER Adapter = ExAllocatePoolZero(NonPagedPool, sizeof(*Adapter), 'tseT');
    ULONG i;

    RtlZeroMemory(Segments, sizeof(Segments));
    for (i = 0; i < SegmentCount; i++)
    {
        ExInitializeFastMutex(&Segments[i].Lock);
        InitializeListHead(&Segments[i].AllocationList);
        Segments[i].SegmentId = i + 1;
        Segments[i].Size = Segments[i].CommitLimit = Size;
        Segments[i].Flags.CpuVisible = 1;
        Segments[i].Flags.CacheCoherent = 1;
        Segments[i].Flags.PopulatedFromSystemMemory = 1;
        Segments[i].CpuBase = Video;
        Used[i] = 0;
    }
    Adapter->Segments = Segments;
    Adapter->SegmentCount = SegmentCount;
    Adapter->Mms2VidMmInterface.QuerySegmentStatus = QuerySegmentStatus;
    Adapter->Mms2VidMmValid = 1;
    return Adapter;
}

static VOID
Place(PDXGKRNL_ADAPTER Adapter, PDXGKVMM_ALLOCATION Allocation)
{
    RtlZeroMemory(Allocation, sizeof(*Allocation));
    DxgkpVidMmInitializeAllocationLifetime(Allocation);
    KeInitializeMutex(&Allocation->ResidencyLock, 0);
    Allocation->Adapter = Adapter;
    Allocation->Size = PICTURE;
    Allocation->SegmentId = 1;
    Allocation->Resident = TRUE;
    Allocation->CpuVisible = TRUE;
    Allocation->CpuAddress = Video;
    Allocation->SystemMemory = NULL;
    InitializeListHead(&Allocation->SegmentEntry);
}

static VOID
Room(VOID)
{
    PDXGKRNL_ADAPTER Adapter = Setup(1, 8 * PICTURE);

    HOST_CHECK_MSG(DxgkVidMmHasRoomForPicture(Adapter, PICTURE), "an empty segment has room");
    Used[0] = 3 * PICTURE;
    HOST_CHECK_MSG(DxgkVidMmHasRoomForPicture(Adapter, PICTURE), "a picture may fill half of the segment");
    Used[0] = 3 * PICTURE + PAGE_SIZE;
    HOST_CHECK_MSG(!DxgkVidMmHasRoomForPicture(Adapter, PICTURE), "half of the segment stays free");
    Used[0] = 0;
    HOST_CHECK_MSG(!DxgkVidMmHasRoomForPicture(Adapter, 5 * PICTURE), "a picture over half of the segment is refused");
    HOST_CHECK_MSG(!DxgkVidMmHasRoomForPicture(Adapter, MAXULONG_PTR), "an absurd size does not wrap");

    Segments[0].Flags.CacheCoherent = 0;
    HOST_CHECK_MSG(!DxgkVidMmHasRoomForPicture(Adapter, PICTURE), "slow memory for the processor is refused");
    Segments[0].Flags.CacheCoherent = 1;
    Segments[0].Flags.PopulatedFromSystemMemory = 0;
    HOST_CHECK_MSG(!DxgkVidMmHasRoomForPicture(Adapter, PICTURE), "the memory of a graphics card is refused");
    Segments[0].Flags.PopulatedFromSystemMemory = 1;
    Segments[0].Flags.Aperture = 1;
    HOST_CHECK_MSG(!DxgkVidMmHasRoomForPicture(Adapter, PICTURE), "an aperture would need its own memory and is refused");
    Segments[0].Flags.Aperture = 0;
    Segments[0].Flags.CpuVisible = 0;
    HOST_CHECK_MSG(!DxgkVidMmHasRoomForPicture(Adapter, PICTURE), "memory the processor cannot reach is refused");
    ExFreePool(Adapter);

    Adapter = Setup(2, 8 * PICTURE);
    Used[0] = 8 * PICTURE;
    HOST_CHECK_MSG(DxgkVidMmHasRoomForPicture(Adapter, PICTURE), "the second segment has room");
    Adapter->Segments = NULL;
    HOST_CHECK_MSG(!DxgkVidMmHasRoomForPicture(Adapter, PICTURE), "an adapter without segments has no room");
    ExFreePool(Adapter);
}

static VOID
Kept(VOID)
{
    DXGKVMM_ALLOCATION Allocation;
    PDXGKRNL_ADAPTER Adapter = Setup(1, 8 * PICTURE);

    Place(Adapter, &Allocation);
    HOST_CHECK_MSG(DxgkVidMmKeepPicture(&Allocation) && Allocation.KeptPicture, "a placed picture is kept");
    Place(Adapter, &Allocation);
    Allocation.Resident = FALSE;
    HOST_CHECK_MSG(!DxgkVidMmKeepPicture(&Allocation) && !Allocation.KeptPicture, "a picture that got ordinary memory is refused");
    Place(Adapter, &Allocation);
    Segments[0].Flags.PopulatedFromSystemMemory = 0;
    HOST_CHECK_MSG(!DxgkVidMmKeepPicture(&Allocation) && !Allocation.KeptPicture, "a picture placed on a graphics card is refused");
    ExFreePool(Adapter);
}

static VOID
Emptied(VOID)
{
    DXGKVMM_ALLOCATION Allocation;
    PDXGKRNL_ADAPTER Adapter = Setup(1, 8 * PICTURE);
    NTSTATUS Status;

    Place(Adapter, &Allocation);
    HOST_CHECK(DxgkVidMmKeepPicture(&Allocation));
    DxgkpVidMmEnsureGlobalsInitialized();
    InsertTailList(&DxgkVidMmAllocationListHead, &Allocation.GlobalAllocationEntry);
    Adapter->VidMmDestroyQueuesBlocked = 1;
    Adapter->KmdExclusiveOwnerThread = PsGetCurrentThread();
    RtlFillMemory(Video, sizeof(Video), 0x5A);

    Status = DxgkVidMmPrepareForIdle(Adapter);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "sleep: 0x%08lx", Status);
    HOST_CHECK_MSG(Allocation.Resident && Allocation.CpuAddress == Video && Allocation.SystemMemory == NULL,
                   "sleep leaves the picture where GDI draws it and takes no copy");
    HOST_CHECK(Video[0] == 0x5A && Allocation.ReferenceCount == 1);

    Status = DxgkpVidMmRecoverAllocationOwned(&Allocation);
    HOST_CHECK_MSG(NT_SUCCESS(Status) && Allocation.Resident && !Allocation.ContentLost && Allocation.CpuAddress == Video,
                   "a reset of the adapter leaves the picture in place");

    Status = DxgkpVidMmPrepareForIdle(Adapter, TRUE);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_BUSY, "a stop that would free the memory is refused: 0x%08lx", Status);
    HOST_CHECK(Allocation.Resident && Allocation.CpuAddress == Video && Allocation.ReferenceCount == 1);
    RemoveEntryList(&Allocation.GlobalAllocationEntry);
    ExFreePool(Adapter);
}

int main(void)
{
    (void)System;
    Room();
    Kept();
    Emptied();
    return HOST_CHECK_DONE();
}
