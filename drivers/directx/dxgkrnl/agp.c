/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AGP aperture of an adapter: driver pools and the AGP memory segment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dxgkrnl_private.h"
#include <initguid.h>

#define NDEBUG
#include <debug.h>

DEFINE_GUID(GUID_AGP_BUS_INTERFACE_STANDARD, 0x2ef74803, 0xd8d3, 0x11d1, 0x9c, 0xaa, 0x00, 0xc0, 0xf0, 0x16, 0x56, 0x36);

#define DXGKP_TAG_AGP 'AgxD'
#define DXGKP_AGP_RATES (DXGK_AGPCOMMAND_AGP1X | DXGK_AGPCOMMAND_AGP2X | DXGK_AGPCOMMAND_AGP4X | DXGK_AGPCOMMAND_AGP8X)
#define DXGKP_AGP_OPTIONS (DXGK_AGPCOMMAND_DISABLE_SBA | DXGK_AGPCOMMAND_DISABLE_FW)

C_ASSERT(DXGK_AGPCOMMAND_DISABLE_SBA == AGP_SET_RATE_DISABLE_SBA);
C_ASSERT(DXGK_AGPCOMMAND_DISABLE_FW == AGP_SET_RATE_DISABLE_FW);

typedef struct _DXGKP_AGP_POOL
{
    LIST_ENTRY ListEntry;
    PVOID VirtualAddress;
    ULONG FirstPage;
    ULONG Pages;
} DXGKP_AGP_POOL, *PDXGKP_AGP_POOL;

static
BOOLEAN
DxgkpAgpPresent(
    _In_ const DXGKRNL_AGP *Agp)
{
    return Agp->Bus.Size != 0;
}

static
ULONG
DxgkpAgpPagesBelowPools(
    _In_ const DXGKRNL_AGP *Agp)
{
    if (IsListEmpty(&Agp->Pools))
        return Agp->Pages;

    return CONTAINING_RECORD(Agp->Pools.Blink, DXGKP_AGP_POOL, ListEntry)->FirstPage;
}

static
VOID
DxgkpAgpDestroyPool(
    _Inout_ PDXGKRNL_AGP Agp,
    _In_ PDXGKP_AGP_POOL Pool)
{
    NTSTATUS Status;

    MmUnmapIoSpace(Pool->VirtualAddress, (SIZE_T)Pool->Pages << PAGE_SHIFT);
    Status = Agp->Bus.FreeMemory(Agp->Bus.AgpContext, Agp->MapHandle, Pool->Pages, Pool->FirstPage);
    if (!NT_SUCCESS(Status))
        DPRINT1("AGP pool pages %lu+%lu are not freed: 0x%08lx\n", Pool->FirstPage, Pool->Pages, Status);
    RemoveEntryList(&Pool->ListEntry);
    ExFreePoolWithTag(Pool, DXGKP_TAG_AGP);
}

VOID
DxgkAgpInitialize(
    _Inout_ PDXGKRNL_ADAPTER Adapter)
{
    ASSERT(!DxgkpAgpPresent(&Adapter->Agp));

    ExInitializeFastMutex(&Adapter->Agp.Lock);
    InitializeListHead(&Adapter->Agp.Pools);
}

VOID
DxgkAgpStop(
    _Inout_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_AGP Agp = &Adapter->Agp;
    AGP_BUS_INTERFACE_STANDARD Bus;

    PAGED_CODE();

    ExAcquireFastMutex(&Agp->Lock);
    if (!DxgkpAgpPresent(Agp))
    {
        ExReleaseFastMutex(&Agp->Lock);
        return;
    }

    while (!IsListEmpty(&Agp->Pools))
        DxgkpAgpDestroyPool(Agp, CONTAINING_RECORD(Agp->Pools.Flink, DXGKP_AGP_POOL, ListEntry));

    Bus = Agp->Bus;
    Bus.ReleaseMemory(Bus.AgpContext, Agp->MapHandle);
    RtlZeroMemory(&Agp->Bus, sizeof(Agp->Bus));
    Agp->MapHandle = NULL;
    Agp->Pages = 0;
    Agp->SegmentPages = 0;
    ExReleaseFastMutex(&Agp->Lock);

    Bus.InterfaceDereference(Bus.AgpContext);
}

VOID
DxgkAgpStart(
    _Inout_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_AGP Agp = &Adapter->Agp;
    AGP_BUS_INTERFACE_STANDARD Bus;
    PVOID MapHandle;
    NTSTATUS Status;
    ULONG Pages;

    PAGED_CODE();

    DxgkAgpStop(Adapter);

    if (Adapter->MiniportContext->IsDisplayOnlyDriver)
        return;

    RtlZeroMemory(&Bus, sizeof(Bus));
    Status = DxgkpQueryPdoInterface(Adapter->PhysicalDeviceObject,
                                    &GUID_AGP_BUS_INTERFACE_STANDARD,
                                    AGP_BUS_INTERFACE_V3_SIZE,
                                    AGP_BUS_INTERFACE_V3,
                                    (PINTERFACE)&Bus);
    if (!NT_SUCCESS(Status))
        return;

    ASSERT(Bus.ReserveMemory != NULL && Bus.MapMemory != NULL && Bus.UnMapMemory != NULL);
    ASSERT(Bus.AgpSize != 0 && (Bus.AgpSize & (PAGE_SIZE - 1)) == 0);

    Pages = (ULONG)(Bus.AgpSize >> PAGE_SHIFT);
    Status = Bus.ReserveMemory(Bus.AgpContext, Pages, MmWriteCombined, &MapHandle, NULL);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("The AGP aperture is not available: 0x%08lx\n", Status);
        Bus.InterfaceDereference(Bus.AgpContext);
        return;
    }

    ExAcquireFastMutex(&Agp->Lock);
    ASSERT(!DxgkpAgpPresent(Agp) && IsListEmpty(&Agp->Pools));
    Agp->Bus = Bus;
    Agp->Bus.Size = AGP_BUS_INTERFACE_V3_SIZE;
    Agp->MapHandle = MapHandle;
    Agp->Pages = Pages;
    Agp->SegmentPages = 0;
    ExReleaseFastMutex(&Agp->Lock);

    DPRINT1("AGP aperture 0x%I64x, %lu MB\n", Bus.AgpBase.QuadPart, Pages >> (20 - PAGE_SHIFT));
}

VOID
DxgkAgpQueryAperture(
    _Inout_ PDXGKRNL_ADAPTER Adapter,
    _Out_ PPHYSICAL_ADDRESS Base,
    _Out_ PULONGLONG AvailableBytes)
{
    PDXGKRNL_AGP Agp = &Adapter->Agp;

    PAGED_CODE();

    ExAcquireFastMutex(&Agp->Lock);
    *Base = Agp->Bus.AgpBase;
    *AvailableBytes = (ULONGLONG)DxgkpAgpPagesBelowPools(Agp) << PAGE_SHIFT;
    ExReleaseFastMutex(&Agp->Lock);
}

NTSTATUS
DxgkAgpClaimSegment(
    _Inout_ PDXGKRNL_ADAPTER Adapter,
    _Out_ PPHYSICAL_ADDRESS Base,
    _Out_ PULONGLONG Bytes)
{
    PDXGKRNL_AGP Agp = &Adapter->Agp;
    NTSTATUS Status = STATUS_DEVICE_CONFIGURATION_ERROR;

    PAGED_CODE();

    ExAcquireFastMutex(&Agp->Lock);
    if (Agp->SegmentPages == 0 && DxgkpAgpPagesBelowPools(Agp) != 0)
    {
        Agp->SegmentPages = DxgkpAgpPagesBelowPools(Agp);
        *Base = Agp->Bus.AgpBase;
        *Bytes = (ULONGLONG)Agp->SegmentPages << PAGE_SHIFT;
        Status = STATUS_SUCCESS;
    }
    ExReleaseFastMutex(&Agp->Lock);

    return Status;
}

PHYSICAL_ADDRESS
DxgkAgpHighestAddress(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PHYSICAL_ADDRESS Highest)
{
    const DXGKRNL_AGP *Agp = &Adapter->Agp;

    if (Agp->SegmentPages != 0 &&
        (Highest.QuadPart <= 0 || Highest.QuadPart > Agp->Bus.MaxPhysicalAddress.QuadPart))
    {
        return Agp->Bus.MaxPhysicalAddress;
    }

    return Highest;
}

static
NTSTATUS
DxgkpAgpCheckRange(
    _In_ const DXGKRNL_AGP *Agp,
    _In_ ULONGLONG OffsetInPages,
    _In_ ULONGLONG NumberOfPages)
{
    if (!DxgkpAgpPresent(Agp))
        return STATUS_DEVICE_NOT_READY;

    if (NumberOfPages == 0 ||
        OffsetInPages >= Agp->SegmentPages ||
        NumberOfPages > Agp->SegmentPages - OffsetInPages)
    {
        return STATUS_INVALID_PARAMETER;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
DxgkAgpMap(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONGLONG OffsetInPages,
    _In_ ULONGLONG NumberOfPages,
    _In_ PMDL Mdl)
{
    const DXGKRNL_AGP *Agp = &Adapter->Agp;
    PHYSICAL_ADDRESS Base;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Mdl != NULL);

    Status = DxgkpAgpCheckRange(Agp, OffsetInPages, NumberOfPages);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = Agp->Bus.MapMemory(Agp->Bus.AgpContext,
                                Agp->MapHandle,
                                (ULONG)NumberOfPages,
                                (ULONG)OffsetInPages,
                                Mdl,
                                &Base);
    ASSERT(!NT_SUCCESS(Status) ||
           Base.QuadPart == Agp->Bus.AgpBase.QuadPart + (LONGLONG)(OffsetInPages << PAGE_SHIFT));
    return Status;
}

NTSTATUS
DxgkAgpUnmap(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONGLONG OffsetInPages,
    _In_ ULONGLONG NumberOfPages)
{
    const DXGKRNL_AGP *Agp = &Adapter->Agp;
    NTSTATUS Status;

    PAGED_CODE();

    Status = DxgkpAgpCheckRange(Agp, OffsetInPages, NumberOfPages);
    if (!NT_SUCCESS(Status))
        return Status;

    return Agp->Bus.UnMapMemory(Agp->Bus.AgpContext,
                                Agp->MapHandle,
                                (ULONG)NumberOfPages,
                                (ULONG)OffsetInPages,
                                NULL);
}

static
BOOLEAN
DxgkpAgpFindPoolSpace(
    _In_ const DXGKRNL_AGP *Agp,
    _In_ ULONG Pages,
    _Out_ PULONG FirstPage,
    _Out_ PLIST_ENTRY *Next)
{
    const DXGKP_AGP_POOL *Pool;
    PLIST_ENTRY Entry;
    ULONG Top = Agp->Pages;

    for (Entry = Agp->Pools.Flink; Entry != &Agp->Pools; Entry = Entry->Flink)
    {
        Pool = CONTAINING_RECORD(Entry, DXGKP_AGP_POOL, ListEntry);
        ASSERT(Pool->FirstPage + Pool->Pages <= Top);
        if (Top - (Pool->FirstPage + Pool->Pages) >= Pages)
            break;
        Top = Pool->FirstPage;
    }

    if (Entry == &Agp->Pools && Top - Agp->SegmentPages < Pages)
        return FALSE;

    *FirstPage = Top - Pages;
    *Next = Entry;
    return TRUE;
}

static
NTSTATUS
APIENTRY
DxgkpAgpAllocatePool(
    _In_ HANDLE Context,
    _In_ ULONG AllocationSize,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _Out_ PPHYSICAL_ADDRESS PhysicalAddress,
    _Outptr_ PVOID *VirtualAddress)
{
    PDXGKRNL_AGP Agp = &((PDXGKRNL_ADAPTER)Context)->Agp;
    PHYSICAL_ADDRESS Address;
    PDXGKP_AGP_POOL Pool;
    PLIST_ENTRY Next;
    NTSTATUS Status;

    PAGED_CODE();

    if (AllocationSize == 0 || PhysicalAddress == NULL || VirtualAddress == NULL)
        return STATUS_INVALID_PARAMETER;
    if (CacheType != MmNonCached && CacheType != MmWriteCombined)
        return STATUS_NOT_SUPPORTED;

    Pool = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Pool), DXGKP_TAG_AGP);
    if (Pool == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Pool->Pages = (AllocationSize >> PAGE_SHIFT) + ((AllocationSize & (PAGE_SIZE - 1)) != 0);

    ExAcquireFastMutex(&Agp->Lock);
    if (!DxgkpAgpPresent(Agp))
    {
        Status = STATUS_DEVICE_NOT_READY;
        goto Fail;
    }
    if (!(Agp->Bus.Capabilities & AGP_CAPABILITIES_MAP_PHYSICAL))
    {
        Status = STATUS_NOT_SUPPORTED;
        goto Fail;
    }
    if (!DxgkpAgpFindPoolSpace(Agp, Pool->Pages, &Pool->FirstPage, &Next))
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Fail;
    }

    Status = Agp->Bus.CommitMemory(Agp->Bus.AgpContext,
                                   Agp->MapHandle,
                                   Pool->Pages,
                                   Pool->FirstPage,
                                   NULL,
                                   &Address);
    if (!NT_SUCCESS(Status))
        goto Fail;

    Pool->VirtualAddress = MmMapIoSpace(Address, (SIZE_T)Pool->Pages << PAGE_SHIFT, CacheType);
    if (Pool->VirtualAddress == NULL)
    {
        Agp->Bus.FreeMemory(Agp->Bus.AgpContext, Agp->MapHandle, Pool->Pages, Pool->FirstPage);
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Fail;
    }

    InsertTailList(Next, &Pool->ListEntry);
    *PhysicalAddress = Address;
    *VirtualAddress = Pool->VirtualAddress;
    ExReleaseFastMutex(&Agp->Lock);
    return STATUS_SUCCESS;

Fail:
    ExReleaseFastMutex(&Agp->Lock);
    ExFreePoolWithTag(Pool, DXGKP_TAG_AGP);
    return Status;
}

static
NTSTATUS
APIENTRY
DxgkpAgpFreePool(
    _In_ HANDLE Context,
    _In_ PVOID VirtualAddress)
{
    PDXGKRNL_AGP Agp = &((PDXGKRNL_ADAPTER)Context)->Agp;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;
    PDXGKP_AGP_POOL Pool;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    ExAcquireFastMutex(&Agp->Lock);
    for (Entry = Agp->Pools.Flink; Entry != &Agp->Pools; Entry = Entry->Flink)
    {
        Pool = CONTAINING_RECORD(Entry, DXGKP_AGP_POOL, ListEntry);
        if (Pool->VirtualAddress == VirtualAddress)
        {
            DxgkpAgpDestroyPool(Agp, Pool);
            Status = STATUS_SUCCESS;
            break;
        }
    }
    ExReleaseFastMutex(&Agp->Lock);

    return Status;
}

static
NTSTATUS
APIENTRY
DxgkpAgpSetCommand(
    _In_ HANDLE Context,
    _In_ ULONG Command)
{
    PDXGKRNL_AGP Agp = &((PDXGKRNL_ADAPTER)Context)->Agp;
    ULONG Rate = Command & DXGKP_AGP_RATES;
    NTSTATUS Status = STATUS_DEVICE_NOT_READY;

    PAGED_CODE();

    if (Rate == 0 || (Rate & (Rate - 1)) != 0 || (Command & ~(DXGKP_AGP_RATES | DXGKP_AGP_OPTIONS)) != 0)
        return STATUS_INVALID_PARAMETER;

    ExAcquireFastMutex(&Agp->Lock);
    if (DxgkpAgpPresent(Agp))
        Status = Agp->Bus.SetRate(Agp->Bus.AgpContext, Command);
    ExReleaseFastMutex(&Agp->Lock);

    return Status;
}

static
VOID
NTAPI
DxgkpAgpServicesReference(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
}

NTSTATUS
DxgkAgpQueryServices(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGK_AGP_INTERFACE Interface)
{
    if (Interface->Version != DXGK_AGP_INTERFACE_VERSION_1 || Interface->Size != sizeof(*Interface))
        return STATUS_INVALID_PARAMETER;
    if (!DxgkpAgpPresent(&Adapter->Agp))
        return STATUS_UNSUCCESSFUL;

    Interface->Context = Adapter;
    Interface->InterfaceReference = DxgkpAgpServicesReference;
    Interface->InterfaceDereference = DxgkpAgpServicesReference;
    Interface->AgpAllocatePool = DxgkpAgpAllocatePool;
    Interface->AgpFreePool = DxgkpAgpFreePool;
    Interface->AgpSetCommand = DxgkpAgpSetCommand;
    return STATUS_SUCCESS;
}
