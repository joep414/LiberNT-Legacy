/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The AGP aperture is shared between the pool of a display driver and its AGP segment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/agp.c"
#include <hostrt.h>

#define APERTURE_BASE 0xE0000000LL
#define APERTURE_PAGES 1024
#define OWNED 0x80000000UL

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DEVICE_OBJECT Pdo;
static ULONG Entries[APERTURE_PAGES];
static LONG References;
static ULONG Reservations, Rate, Views, Queries;
static ULONG Capabilities, BusPages;
static MEMORY_CACHING_TYPE ViewType;
static BOOLEAN Present, RefuseReserve, RefuseCommit, RefuseView, RefuseMap;
static UCHAR View[1];
static BOOLEAN Viewed[APERTURE_PAGES];
static ULONG ViewUnmaps;
static SIZE_T ViewBytes;

static VOID NTAPI Reference(PVOID Context) { HOST_CHECK(Context == Entries); References++; }
static VOID NTAPI Dereference(PVOID Context) { HOST_CHECK(Context == Entries && References > 0); References--; }

static NTSTATUS NTAPI
Reserve(PVOID Context, ULONG Pages, MEMORY_CACHING_TYPE Type, PVOID *Handle, PHYSICAL_ADDRESS *Physical)
{
    HOST_CHECK(Context == Entries && Type == MmWriteCombined);
    if (RefuseReserve)
        return STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK_MSG(Pages == BusPages && Reservations == 0, "the whole aperture is reserved once");
    Reservations++;
    *Handle = &Reservations;
    if (Physical != NULL)
        Physical->QuadPart = APERTURE_BASE;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
Release(PVOID Context, PVOID Handle)
{
    HOST_CHECK(Context == Entries && Handle == &Reservations && Reservations == 1);
    HOST_CHECK_MSG(References == 1, "the reservation is released before the interface");
    Reservations--;
    RtlZeroMemory(Entries, sizeof(Entries));
    return STATUS_SUCCESS;
}

static BOOLEAN
Set(ULONG Offset, ULONG Pages, BOOLEAN Mapped, ULONG Kind)
{
    ULONG i;

    HOST_CHECK(Pages != 0 && Offset < BusPages && Pages <= BusPages - Offset);
    for (i = Offset; i < Offset + Pages; i++)
    {
        if (Mapped && Entries[i] != 0)
            return FALSE;
        HOST_CHECK_MSG(Mapped || Entries[i] == 0 || (Entries[i] & OWNED) == Kind, "page %u is dropped as what it is", i);
    }
    for (i = Offset; i < Offset + Pages; i++)
        Entries[i] = Mapped ? (Kind | 1) : 0;
    return TRUE;
}

static NTSTATUS NTAPI
Commit(PVOID Context, PVOID Handle, ULONG Pages, ULONG Offset, PMDL Mdl, PHYSICAL_ADDRESS *Base)
{
    HOST_CHECK(Context == Entries && Handle == &Reservations && Mdl == NULL);
    if (RefuseCommit)
        return STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK_MSG(Set(Offset, Pages, TRUE, OWNED), "two pools never share a page");
    Base->QuadPart = APERTURE_BASE + ((LONGLONG)Offset << PAGE_SHIFT);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
Free(PVOID Context, PVOID Handle, ULONG Pages, ULONG Offset)
{
    HOST_CHECK(Context == Entries && Handle == &Reservations);
    HOST_CHECK_MSG(!Viewed[Offset], "the view goes before the pages");
    Set(Offset, Pages, FALSE, OWNED);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
Map(PVOID Context, PVOID Handle, ULONG Pages, ULONG Offset, PMDL Mdl, PHYSICAL_ADDRESS *Base)
{
    HOST_CHECK(Context == Entries && Handle == &Reservations && Mdl != NULL && Base != NULL);
    HOST_CHECK_MSG((Entries[Offset + Pages - 1] & OWNED) == 0, "a map does not reach a pool");
    if (RefuseMap || !Set(Offset, Pages, TRUE, 0))
        return STATUS_INVALID_PARAMETER;
    Base->QuadPart = APERTURE_BASE + ((LONGLONG)Offset << PAGE_SHIFT);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
UnMap(PVOID Context, PVOID Handle, ULONG Pages, ULONG Offset, PMDL Mdl)
{
    HOST_CHECK(Context == Entries && Handle == &Reservations);
    (void)Mdl;
    Set(Offset, Pages, FALSE, 0);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
SetRate(PVOID Context, ULONG Value)
{
    HOST_CHECK(Context == Entries);
    Rate = Value;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkpQueryPdoInterface(PDEVICE_OBJECT Device, const GUID *Type, USHORT Size, USHORT Version, PINTERFACE Interface)
{
    AGP_BUS_INTERFACE_STANDARD Bus;

    Queries++;
    HOST_CHECK(Device == &Pdo && IsEqualGUID(Type, &GUID_AGP_BUS_INTERFACE_STANDARD));
    HOST_CHECK(Version == AGP_BUS_INTERFACE_V3 && Size == AGP_BUS_INTERFACE_V3_SIZE);
    RtlZeroMemory(Interface, Size);
    if (!Present)
        return STATUS_NOT_SUPPORTED;
    RtlZeroMemory(&Bus, sizeof(Bus));
    Bus.Size = Size;
    Bus.Version = Version;
    Bus.AgpContext = Entries;
    Bus.InterfaceReference = Reference;
    Bus.InterfaceDereference = Dereference;
    Bus.Capabilities = Capabilities;
    Bus.ReserveMemory = Reserve;
    Bus.ReleaseMemory = Release;
    Bus.CommitMemory = Commit;
    Bus.FreeMemory = Free;
    Bus.SetRate = SetRate;
    Bus.AgpSize = (SIZE_T)BusPages << PAGE_SHIFT;
    Bus.AgpBase.QuadPart = APERTURE_BASE;
    Bus.MaxPhysicalAddress.QuadPart = MAXULONG;
    Bus.MapMemory = Map;
    Bus.UnMapMemory = UnMap;
    RtlCopyMemory(Interface, &Bus, Size);
    References++;
    return STATUS_SUCCESS;
}

PVOID NTAPI
MmMapIoSpace(PHYSICAL_ADDRESS PhysicalAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE CacheType)
{
    if (RefuseView)
        return NULL;
    Views++;
    Viewed[(PhysicalAddress.QuadPart - APERTURE_BASE) >> PAGE_SHIFT] = TRUE;
    ViewType = CacheType;
    ViewBytes = NumberOfBytes;
    return View + (ULONG_PTR)(PhysicalAddress.QuadPart - APERTURE_BASE);
}

VOID NTAPI
MmUnmapIoSpace(PVOID BaseAddress, SIZE_T NumberOfBytes)
{
    HOST_CHECK(BaseAddress != NULL && NumberOfBytes != 0 && (NumberOfBytes & (PAGE_SIZE - 1)) == 0);
    HOST_CHECK(Views > 0);
    HOST_CHECK(Viewed[((ULONG_PTR)BaseAddress - (ULONG_PTR)View) >> PAGE_SHIFT]);
    Viewed[((ULONG_PTR)BaseAddress - (ULONG_PTR)View) >> PAGE_SHIFT] = FALSE;
    Views--;
    ViewUnmaps++;
}

static VOID
Reset(VOID)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Entries, sizeof(Entries));
    Adapter.PhysicalDeviceObject = &Pdo;
    Adapter.MiniportContext = &Miniport;
    Miniport.IsDisplayOnlyDriver = FALSE;
    References = Reservations = Rate = Views = Queries = ViewUnmaps = 0;
    Capabilities = AGP_CAPABILITIES_MAP_PHYSICAL;
    BusPages = APERTURE_PAGES;
    Present = TRUE;
    RefuseReserve = RefuseCommit = RefuseView = RefuseMap = FALSE;
    DxgkAgpInitialize(&Adapter);
}

static ULONG
Used(VOID)
{
    ULONG i, Count = 0;

    for (i = 0; i < APERTURE_PAGES; i++)
        Count += Entries[i] != 0;
    return Count;
}

static VOID
Services(PDXGK_AGP_INTERFACE Agp)
{
    RtlZeroMemory(Agp, sizeof(*Agp));
    Agp->Size = sizeof(*Agp);
    Agp->Version = DXGK_AGP_INTERFACE_VERSION_1;
    HOST_CHECK(DxgkAgpQueryServices(&Adapter, Agp) == STATUS_SUCCESS);
    if (Agp->InterfaceReference == NULL)
        exit(HOST_CHECK_DONE());
    HOST_CHECK(Agp->Context == &Adapter && Agp->Size == sizeof(*Agp) && Agp->Version == DXGK_AGP_INTERFACE_VERSION_1);
    HOST_CHECK(Agp->InterfaceReference != NULL && Agp->InterfaceDereference != NULL);
    Agp->InterfaceReference(Agp->Context);
    Agp->InterfaceDereference(Agp->Context);
    HOST_CHECK(References == 1);
}

static VOID
test_no_agp(VOID)
{
    PHYSICAL_ADDRESS Base = {{ 1, 1 }}, Highest;
    ULONGLONG Size = 1;
    DXGK_AGP_INTERFACE Agp;

    Reset();
    Present = FALSE;
    DxgkAgpStart(&Adapter);
    DxgkAgpQueryAperture(&Adapter, &Base, &Size);
    HOST_CHECK(Base.QuadPart == 0 && Size == 0);
    HOST_CHECK(DxgkAgpClaimSegment(&Adapter, &Base, &Size) == STATUS_DEVICE_CONFIGURATION_ERROR);
    Agp.Size = sizeof(Agp);
    Agp.Version = DXGK_AGP_INTERFACE_VERSION_1;
    Agp.AgpAllocatePool = (PVOID)1;
    HOST_CHECK(DxgkAgpQueryServices(&Adapter, &Agp) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(Agp.AgpAllocatePool == (PVOID)1);
    Highest.QuadPart = -1;
    HOST_CHECK(DxgkAgpHighestAddress(&Adapter, Highest).QuadPart == -1);
    DxgkAgpStop(&Adapter);

    Present = TRUE;
    RefuseReserve = TRUE;
    DxgkAgpStart(&Adapter);
    DxgkAgpQueryAperture(&Adapter, &Base, &Size);
    HOST_CHECK(Base.QuadPart == 0 && Size == 0);
    HOST_CHECK_MSG(References == 0, "an interface that is not used is given back");

    Reset();
    Miniport.IsDisplayOnlyDriver = TRUE;
    DxgkAgpStart(&Adapter);
    HOST_CHECK_MSG(Queries == 0, "a display-only driver does not switch the card to AGP transfers");
}

static VOID
test_segment(VOID)
{
    PHYSICAL_ADDRESS Base, Highest;
    ULONGLONG Size;
    MDL Mdl;

    Reset();
    DxgkAgpStart(&Adapter);
    HOST_CHECK(References == 1 && Reservations == 1);
    DxgkAgpQueryAperture(&Adapter, &Base, &Size);
    HOST_CHECK(Base.QuadPart == APERTURE_BASE && Size == (ULONGLONG)APERTURE_PAGES << PAGE_SHIFT);

    Highest.QuadPart = -1;
    HOST_CHECK_MSG(DxgkAgpHighestAddress(&Adapter, Highest).QuadPart == -1, "an adapter without an AGP segment keeps its limit");
    HOST_CHECK(DxgkAgpClaimSegment(&Adapter, &Base, &Size) == STATUS_SUCCESS);
    HOST_CHECK(Base.QuadPart == APERTURE_BASE && Size == (ULONGLONG)APERTURE_PAGES << PAGE_SHIFT);
    HOST_CHECK_MSG(DxgkAgpClaimSegment(&Adapter, &Base, &Size) == STATUS_DEVICE_CONFIGURATION_ERROR, "only one AGP segment exists");

    HOST_CHECK_MSG(DxgkAgpHighestAddress(&Adapter, Highest).QuadPart == MAXULONG, "the table holds addresses below 4 GB");
    Highest.QuadPart = 0;
    HOST_CHECK(DxgkAgpHighestAddress(&Adapter, Highest).QuadPart == MAXULONG);
    Highest.QuadPart = 0x7FFFFFFF;
    HOST_CHECK(DxgkAgpHighestAddress(&Adapter, Highest).QuadPart == 0x7FFFFFFF);

    HOST_CHECK(DxgkAgpMap(&Adapter, 16, 4, &Mdl) == STATUS_SUCCESS);
    HOST_CHECK(Used() == 4 && Entries[16] != 0 && Entries[19] != 0);
    HOST_CHECK(DxgkAgpMap(&Adapter, APERTURE_PAGES - 1, 2, &Mdl) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DxgkAgpMap(&Adapter, APERTURE_PAGES, 1, &Mdl) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DxgkAgpMap(&Adapter, 0, 0, &Mdl) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DxgkAgpMap(&Adapter, 0x100000000ULL + 32, 1, &Mdl) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DxgkAgpMap(&Adapter, 32, 0x100000001ULL, &Mdl) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Used() == 4);
    RefuseMap = TRUE;
    HOST_CHECK(DxgkAgpMap(&Adapter, 32, 4, &Mdl) == STATUS_INVALID_PARAMETER);
    RefuseMap = FALSE;
    HOST_CHECK(DxgkAgpUnmap(&Adapter, 16, 4) == STATUS_SUCCESS);
    HOST_CHECK(Used() == 0);
    HOST_CHECK(DxgkAgpUnmap(&Adapter, APERTURE_PAGES, 1) == STATUS_INVALID_PARAMETER);

    DxgkAgpStop(&Adapter);
    HOST_CHECK(References == 0 && Reservations == 0);
    Highest.QuadPart = -1;
    HOST_CHECK(DxgkAgpHighestAddress(&Adapter, Highest).QuadPart == -1);
    DxgkAgpStop(&Adapter);
    HOST_CHECK(DxgkAgpMap(&Adapter, 0, 1, &Mdl) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(DxgkAgpUnmap(&Adapter, 0, 1) == STATUS_DEVICE_NOT_READY);

    DxgkAgpStart(&Adapter);
    HOST_CHECK_MSG(DxgkAgpClaimSegment(&Adapter, &Base, &Size) == STATUS_SUCCESS, "a new start may claim the segment again");
    DxgkAgpStart(&Adapter);
    HOST_CHECK_MSG(References == 1 && Reservations == 1, "a start after a failed one takes the bus over cleanly");
    HOST_CHECK(DxgkAgpClaimSegment(&Adapter, &Base, &Size) == STATUS_SUCCESS);
    DxgkAgpStop(&Adapter);
}

static VOID
test_pool(VOID)
{
    PHYSICAL_ADDRESS Physical[4], Base;
    PVOID Virtual[4];
    ULONGLONG Size;
    DXGK_AGP_INTERFACE Agp;
    MDL Mdl;
    ULONG i;

    Reset();
    DxgkAgpStart(&Adapter);
    Services(&Agp);
    for (i = 0; i < 3; i++)
    {
        HOST_CHECK(Agp.AgpAllocatePool(Agp.Context, 3 * PAGE_SIZE + 1, MmWriteCombined, &Physical[i], &Virtual[i]) == STATUS_SUCCESS);
        HOST_CHECK(Physical[i].QuadPart == APERTURE_BASE + ((LONGLONG)(APERTURE_PAGES - 4 * (i + 1)) << PAGE_SHIFT));
        HOST_CHECK(Virtual[i] == View + (ULONG_PTR)(Physical[i].QuadPart - APERTURE_BASE));
        HOST_CHECK(ViewType == MmWriteCombined && ViewBytes == 4 * PAGE_SIZE);
    }
    HOST_CHECK(Used() == 12 && Views == 3);
    DxgkAgpQueryAperture(&Adapter, &Base, &Size);
    HOST_CHECK_MSG(Size == (ULONGLONG)(APERTURE_PAGES - 12) << PAGE_SHIFT, "the segment gets what the pools leave");

    RefuseView = TRUE;
    HOST_CHECK(Agp.AgpFreePool(Agp.Context, Virtual[1]) == STATUS_SUCCESS);
    HOST_CHECK(Agp.AgpFreePool(Agp.Context, Virtual[1]) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Agp.AgpFreePool(Agp.Context, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Used() == 8);
    HOST_CHECK(Agp.AgpAllocatePool(Agp.Context, PAGE_SIZE, MmWriteCombined, &Physical[3], &Virtual[3]) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(Used() == 8, "pages without a view are given back");
    RefuseView = FALSE;
    HOST_CHECK(Agp.AgpAllocatePool(Agp.Context, 4 * PAGE_SIZE, MmNonCached, &Physical[3], &Virtual[3]) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Physical[3].QuadPart == Physical[1].QuadPart, "a freed place is used again");
    HOST_CHECK(ViewType == MmNonCached);

    RefuseCommit = TRUE;
    HOST_CHECK(Agp.AgpAllocatePool(Agp.Context, PAGE_SIZE, MmWriteCombined, &Physical[1], &Virtual[1]) == STATUS_INSUFFICIENT_RESOURCES);
    RefuseCommit = FALSE;
    HOST_CHECK(Agp.AgpAllocatePool(Agp.Context, 0, MmWriteCombined, &Physical[1], &Virtual[1]) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Agp.AgpAllocatePool(Agp.Context, PAGE_SIZE, MmCached, &Physical[1], &Virtual[1]) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(Agp.AgpAllocatePool(Agp.Context, MAXULONG, MmWriteCombined, &Physical[1], &Virtual[1]) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Agp.AgpAllocatePool(Agp.Context, (APERTURE_PAGES - 11) * PAGE_SIZE, MmWriteCombined, &Physical[1], &Virtual[1]) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Agp.AgpAllocatePool(Agp.Context, PAGE_SIZE, MmWriteCombined, NULL, &Virtual[1]) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Agp.AgpAllocatePool(Agp.Context, PAGE_SIZE, MmWriteCombined, &Physical[1], NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Used() == 12 && Views == 3);

    HOST_CHECK(DxgkAgpClaimSegment(&Adapter, &Base, &Size) == STATUS_SUCCESS);
    HOST_CHECK(Size == (ULONGLONG)(APERTURE_PAGES - 12) << PAGE_SHIFT);
    HOST_CHECK_MSG(DxgkAgpMap(&Adapter, APERTURE_PAGES - 13, 2, &Mdl) == STATUS_INVALID_PARAMETER, "the segment never reaches a pool");
    HOST_CHECK(DxgkAgpUnmap(&Adapter, APERTURE_PAGES - 12, 1) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DxgkAgpMap(&Adapter, APERTURE_PAGES - 13, 1, &Mdl) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Agp.AgpAllocatePool(Agp.Context, PAGE_SIZE, MmWriteCombined, &Physical[1], &Virtual[1]) == STATUS_INSUFFICIENT_RESOURCES,
                   "the segment owns the rest of the aperture");

    ViewUnmaps = 0;
    DxgkAgpStop(&Adapter);
    HOST_CHECK_MSG(Views == 0 && ViewUnmaps == 3, "forgotten pools lose their views at stop");
    HOST_CHECK(References == 0 && Reservations == 0 && Used() == 0);
    HOST_CHECK_MSG(Agp.AgpFreePool(Agp.Context, Virtual[0]) == STATUS_INVALID_PARAMETER, "a driver may be late");
    HOST_CHECK(Agp.AgpAllocatePool(Agp.Context, PAGE_SIZE, MmWriteCombined, &Physical[1], &Virtual[1]) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(Agp.AgpSetCommand(Agp.Context, DXGK_AGPCOMMAND_AGP1X) == STATUS_DEVICE_NOT_READY);

    Reset();
    Capabilities = 0;
    DxgkAgpStart(&Adapter);
    Services(&Agp);
    HOST_CHECK_MSG(Agp.AgpAllocatePool(Agp.Context, PAGE_SIZE, MmWriteCombined, &Physical[1], &Virtual[1]) == STATUS_NOT_SUPPORTED,
                   "the processor cannot use this aperture");
    HOST_CHECK(Used() == 0);
    DxgkAgpStop(&Adapter);
}

static VOID
test_command(VOID)
{
    static const ULONG Bad[] = { 0, 3, 0x10, 0x40001, DXGK_AGPCOMMAND_DISABLE_SBA, 0xF };
    DXGK_AGP_INTERFACE Agp;
    ULONG i;

    Reset();
    DxgkAgpStart(&Adapter);
    Services(&Agp);
    for (i = 0; i < 4; i++)
    {
        HOST_CHECK(Agp.AgpSetCommand(Agp.Context, 1u << i) == STATUS_SUCCESS);
        HOST_CHECK(Rate == 1u << i);
    }
    HOST_CHECK(Agp.AgpSetCommand(Agp.Context, DXGK_AGPCOMMAND_AGP2X | DXGK_AGPCOMMAND_DISABLE_SBA | DXGK_AGPCOMMAND_DISABLE_FW) == STATUS_SUCCESS);
    HOST_CHECK(Rate == (2 | AGP_SET_RATE_DISABLE_SBA | AGP_SET_RATE_DISABLE_FW));
    Rate = 0;
    for (i = 0; i < RTL_NUMBER_OF(Bad); i++)
        HOST_CHECK_MSG(Agp.AgpSetCommand(Agp.Context, Bad[i]) == STATUS_INVALID_PARAMETER && Rate == 0, "command 0x%x is refused", Bad[i]);

    Agp.Version = 2;
    HOST_CHECK(DxgkAgpQueryServices(&Adapter, &Agp) == STATUS_INVALID_PARAMETER);
    Agp.Version = 1;
    Agp.Size--;
    HOST_CHECK(DxgkAgpQueryServices(&Adapter, &Agp) == STATUS_INVALID_PARAMETER);
    DxgkAgpStop(&Adapter);
}

int main(void)
{
    test_no_agp();
    test_segment();
    test_pool();
    test_command();
    return HOST_CHECK_DONE();
}
