/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Miniports reserve, back and map AGP memory through the video port driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include "subsystems/win/win32k/drivers/videoprt/agp.c"
#include "subsystems/win/win32k/drivers/videoprt/services.c"
#include <hostrt.h>
#include <stdlib.h>

#define APERTURE    0xE0000000ULL
#define PROCESS     ((HANDLE)0x44)
#define OWN_HANDLE  ((HANDLE)0x4C)
#define USER_VIEW   ((PVOID)0x700000)

static POBJECT_TYPE ProcessType;
POBJECT_TYPE *PsProcessType = &ProcessType;
static UCHAR Kernel[1];
static LONG BusReferences;
static ULONG Queries, KernelMaps, UserMaps, Handles, UserProtect;
static USHORT BusVersion;
static BOOLEAN BusPresent, FailMap;
static ULONG Capabilities;
static PHYSICAL_ADDRESS MapAddress;
static SIZE_T MapSize;
static MEMORY_CACHING_TYPE MapType, ReserveType;
static ULONG Committed;
static const PEPROCESS Client = (PEPROCESS)0x9000;
static LONG ClientReferences;
static DRIVER_OBJECT BusDriver;
static PDEVICE_OBJECT Bus;
static VIDEO_PORT_DEVICE_EXTENSION *Device;

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Bytes, MEMORY_CACHING_TYPE Type)
{
    if (FailMap)
        return NULL;
    KernelMaps++;
    MapAddress = Address;
    MapSize = Bytes;
    MapType = Type;
    return Kernel;
}

VOID NTAPI MmUnmapIoSpace(PVOID Address, SIZE_T Bytes)
{
    HOST_CHECK(Address == Kernel && Bytes == MapSize);
    KernelMaps--;
}

NTSTATUS NTAPI IntVideoPortMapPhysicalMemory(HANDLE Process, PHYSICAL_ADDRESS Address, ULONG Bytes, ULONG Protect, PVOID *View)
{
    HOST_CHECK(Process == PROCESS && *View == NULL);
    if (FailMap)
        return STATUS_NO_MEMORY;
    UserMaps++;
    MapAddress = Address;
    MapSize = Bytes;
    UserProtect = Protect;
    *View = USER_VIEW;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    (void)Access; (void)Type; (void)Information;
    if (Handle != PROCESS || Mode != KernelMode)
        return STATUS_INVALID_HANDLE;
    ClientReferences++;
    *Object = Client;
    return STATUS_SUCCESS;
}

LONG_PTR NTAPI ObfDereferenceObject(PVOID Object)
{
    if (Object == Client)
        ClientReferences--;
    return 1;
}

NTSTATUS NTAPI ObOpenObjectByPointer(PVOID Object, ULONG Attributes, PACCESS_STATE State, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PHANDLE Handle)
{
    (void)State; (void)Access; (void)Type; (void)Mode;
    HOST_CHECK(Object == Client && (Attributes & OBJ_KERNEL_HANDLE));
    Handles++;
    *Handle = OWN_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == OWN_HANDLE);
    Handles--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwUnmapViewOfSection(HANDLE Process, PVOID View)
{
    HOST_CHECK(Process == OWN_HANDLE && View == USER_VIEW);
    UserMaps--;
    return STATUS_SUCCESS;
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT Target, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER Offset, PKEVENT Event, PIO_STATUS_BLOCK IoStatus)
{
    PIRP Irp = IoAllocateIrp(Target->StackSize, FALSE);

    (void)Buffer; (void)Length; (void)Offset;
    IoGetNextIrpStackLocation(Irp)->MajorFunction = (UCHAR)Major;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatus;
    return Irp;
}

static VOID NTAPI BusReference(PVOID Context) { HOST_CHECK(Context == Bus); BusReferences++; }
static VOID NTAPI BusDereference(PVOID Context) { HOST_CHECK(Context == Bus); BusReferences--; }

static NTSTATUS NTAPI BusReserve(PVOID Context, ULONG Pages, MEMORY_CACHING_TYPE Type, PVOID *Handle, PHYSICAL_ADDRESS *Address)
{
    HOST_CHECK(Context == Bus);
    ReserveType = Type;
    if (Pages > 1024 || Type == MmCached)
        return STATUS_INSUFFICIENT_RESOURCES;
    *Handle = &Committed;
    Address->QuadPart = APERTURE;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI BusRelease(PVOID Context, PVOID Handle)
{
    HOST_CHECK(Context == Bus && Handle == &Committed);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI BusCommit(PVOID Context, PVOID Handle, ULONG Pages, ULONG Offset, PMDL Mdl, PHYSICAL_ADDRESS *Address)
{
    HOST_CHECK(Context == Bus && Handle == &Committed && Mdl == NULL);
    Committed += Pages;
    Address->QuadPart = APERTURE + ((ULONG64)Offset << PAGE_SHIFT);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI BusFree(PVOID Context, PVOID Handle, ULONG Pages, ULONG Offset)
{
    (void)Offset;
    HOST_CHECK(Context == Bus && Handle == &Committed);
    Committed -= Pages;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI BusSetRate(PVOID Context, ULONG Rate) { HOST_CHECK(Context == Bus); return Rate == 2 ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED; }

static NTSTATUS NTAPI BusPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PAGP_BUS_INTERFACE_STANDARD Agp = (PVOID)Stack->Parameters.QueryInterface.Interface;
    USHORT Version = Stack->Parameters.QueryInterface.Version;
    NTSTATUS Status = STATUS_NOT_SUPPORTED;

    HOST_CHECK(DeviceObject == Bus && Stack->MinorFunction == IRP_MN_QUERY_INTERFACE);
    Queries++;
    if (BusPresent && Version <= BusVersion &&
        IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType, &GUID_AGP_BUS_INTERFACE_STANDARD))
    {
        HOST_CHECK(Stack->Parameters.QueryInterface.Size == (Version == 1 ? AGP_BUS_INTERFACE_V1_SIZE : AGP_BUS_INTERFACE_V2_SIZE));
        Agp->Size = Stack->Parameters.QueryInterface.Size;
        Agp->Version = Version;
        Agp->AgpContext = Bus;
        Agp->InterfaceReference = BusReference;
        Agp->InterfaceDereference = BusDereference;
        Agp->Capabilities = Capabilities;
        Agp->ReserveMemory = BusReserve;
        Agp->ReleaseMemory = BusRelease;
        Agp->CommitMemory = BusCommit;
        Agp->FreeMemory = BusFree;
        if (Version >= 2)
            Agp->SetRate = BusSetRate;
        BusReferences++;
        Status = STATUS_SUCCESS;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static VOID Reset(VOID)
{
    RtlZeroMemory(&Device->AgpInterface, sizeof(Device->AgpInterface));
    BusReferences = 0;
    Queries = 0;
    BusVersion = 4;
    BusPresent = TRUE;
    FailMap = FALSE;
    Capabilities = AGP_CAPABILITIES_MAP_PHYSICAL;
}

static VOID TestInterface(PVOID Miniport)
{
    VIDEO_PORT_AGP_SERVICES Services;
    VIDEO_PORT_AGP_INTERFACE_2 Agp;

    Reset();
    BusPresent = FALSE;
    HOST_CHECK(!VideoPortGetAgpServices(Miniport, &Services));
    HOST_CHECK(!VideoPortGetAgpServices(Miniport, &Services));
    HOST_CHECK(Device->AgpInterface.Size == 0 && BusReferences == 0);

    BusPresent = TRUE;
    HOST_CHECK(VideoPortGetAgpServices(Miniport, &Services) && BusReferences == 1);
    HOST_CHECK(Services.AllocationLimit == (ULONGLONG)SharedUserData->NumberOfPhysicalPages * PAGE_SIZE / 8);
    Queries = 0;
    HOST_CHECK(VideoPortGetAgpServices(Miniport, &Services) && BusReferences == 1 && Queries == 0);

    RtlZeroMemory(&Agp, sizeof(Agp));
    Agp.Size = sizeof(Agp);
    Agp.Version = VIDEO_PORT_AGP_INTERFACE_VERSION_2;
    HOST_CHECK(VideoPortQueryServices(Miniport, VideoPortServicesAGP, (PINTERFACE)&Agp) == NO_ERROR);
    HOST_CHECK(BusReferences == 2 && Agp.Context == Miniport);
    HOST_CHECK(Agp.AgpSetRate(Agp.Context, 2) && !Agp.AgpSetRate(Agp.Context, 8));
    Agp.InterfaceReference(Agp.Context);
    HOST_CHECK(BusReferences == 3);
    Agp.InterfaceDereference(Agp.Context);
    Agp.InterfaceDereference(Agp.Context);
    HOST_CHECK(BusReferences == 1);
    IntAgpReleaseInterface(Device);
    IntAgpReleaseInterface(Device);
    HOST_CHECK(BusReferences == 0 && Device->AgpInterface.Size == 0);

    Reset();
    BusVersion = 1;
    HOST_CHECK(VideoPortGetAgpServices(Miniport, &Services));
    HOST_CHECK(VideoPortQueryServices(Miniport, VideoPortServicesAGP, (PINTERFACE)&Agp) != NO_ERROR);
    HOST_CHECK(BusReferences == 1);
}

static VOID TestMemory(PVOID Miniport)
{
    VIDEO_PORT_AGP_SERVICES Agp;
    PHYSICAL_ADDRESS Address;
    PVOID Physical, Virtual, Base;

    Reset();
    HOST_CHECK(VideoPortGetAgpServices(Miniport, &Agp));
    Physical = &Agp;
    Address = Agp.AgpReservePhysical(Miniport, 4096, VpWriteCombined, &Physical);
    HOST_CHECK(Address.QuadPart == 0 && Physical == NULL);
    Address = Agp.AgpReservePhysical(Miniport, 100, VpNonCached, &Physical);
    HOST_CHECK(Physical != NULL && ReserveType == MmNonCached);
    HOST_CHECK(Agp.AgpReserveVirtual(Miniport, NULL, Physical, &Virtual) == Kernel && MapType == MmNonCached);
    Agp.AgpReleaseVirtual(Miniport, Virtual);
    Agp.AgpReleasePhysical(Miniport, Physical);

    Address = Agp.AgpReservePhysical(Miniport, 100, VpWriteCombined, &Physical);
    HOST_CHECK(Address.QuadPart == APERTURE && ReserveType == MmWriteCombined);
    HOST_CHECK(Agp.AgpCommitPhysical(Miniport, Physical, 10, 3) && Committed == 10);
    Base = Agp.AgpReserveVirtual(Miniport, NULL, Physical, &Virtual);
    HOST_CHECK(Base == Kernel && KernelMaps == 1 && MapType == MmWriteCombined);
    HOST_CHECK(MapAddress.QuadPart == APERTURE && MapSize == 100 * PAGE_SIZE);
    HOST_CHECK(Agp.AgpCommitVirtual(Miniport, Virtual, 10, 3) == Kernel + 3 * PAGE_SIZE);
    HOST_CHECK(Agp.AgpCommitVirtual(Miniport, Virtual, 87, 13) == Kernel + 13 * PAGE_SIZE);
    HOST_CHECK(Agp.AgpCommitVirtual(Miniport, Virtual, 88, 13) == NULL);
    HOST_CHECK(Agp.AgpCommitVirtual(Miniport, Virtual, 1, MAXULONG) == NULL);
    HOST_CHECK(Agp.AgpCommitVirtual(Miniport, Virtual, 0, 0) == NULL);
    Agp.AgpFreeVirtual(Miniport, Virtual, 10, 3);
    Agp.AgpReleaseVirtual(Miniport, Virtual);
    HOST_CHECK(KernelMaps == 0);

    Base = Agp.AgpReserveVirtual(Miniport, PROCESS, Physical, &Virtual);
    HOST_CHECK(Base == USER_VIEW && UserMaps == 1 && UserProtect == (PAGE_READWRITE | PAGE_WRITECOMBINE));
    HOST_CHECK(MapAddress.QuadPart == APERTURE && MapSize == 100 * PAGE_SIZE && ClientReferences == 1);
    HOST_CHECK(Agp.AgpCommitVirtual(Miniport, Virtual, 10, 3) == (PUCHAR)USER_VIEW + 3 * PAGE_SIZE);
    Agp.AgpFreeVirtual(Miniport, Virtual, 10, 3);
    Agp.AgpFreePhysical(Miniport, Physical, 10, 3);
    HOST_CHECK(Committed == 0);
    Agp.AgpReleasePhysical(Miniport, Physical);
    Agp.AgpReleaseVirtual(Miniport, Virtual);
    HOST_CHECK(UserMaps == 0 && ClientReferences == 0 && Handles == 0);

    Agp.AgpReservePhysical(Miniport, 100, VpWriteCombined, &Physical);
    FailMap = TRUE;
    Virtual = &Agp;
    HOST_CHECK(Agp.AgpReserveVirtual(Miniport, NULL, Physical, &Virtual) == NULL && Virtual == NULL);
    HOST_CHECK(Agp.AgpReserveVirtual(Miniport, PROCESS, Physical, &Virtual) == NULL && ClientReferences == 0);
    FailMap = FALSE;
    HOST_CHECK(Agp.AgpReserveVirtual(Miniport, (HANDLE)0x99, Physical, &Virtual) == NULL && UserMaps == 0);
    Device->AgpInterface.Capabilities = 0;
    HOST_CHECK(Agp.AgpReserveVirtual(Miniport, NULL, Physical, &Virtual) == NULL && KernelMaps == 0);
    Agp.AgpReleasePhysical(Miniport, Physical);
}

int main(void)
{
    BusDriver.MajorFunction[IRP_MJ_PNP] = BusPnp;
    IoCreateDevice(&BusDriver, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Bus);
    Device = calloc(1, sizeof(*Device) + 64);
    Device->NextDeviceObject = Bus;
    SharedUserData->NumberOfPhysicalPages = 0x20000;
    TestInterface(&Device->MiniPortDeviceExtension);
    TestMemory(&Device->MiniPortDeviceExtension);
    return HOST_CHECK_DONE();
}
