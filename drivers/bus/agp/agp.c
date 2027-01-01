/*
 * PROJECT:     LiberNT AGP bus filter driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Attaching to the AGP bridge, Plug and Play and power
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include "agp.h"

#define NDEBUG
#include <debug.h>

DRIVER_INITIALIZE DriverEntry;
static DRIVER_ADD_DEVICE AgpAddDevice;
static DRIVER_UNLOAD AgpUnload;
static DRIVER_DISPATCH AgpDispatchPnp;
static DRIVER_DISPATCH AgpDispatchPower;
static DRIVER_DISPATCH AgpDispatchPass;
static IO_COMPLETION_ROUTINE AgpDevicePowered;

static
NTSTATUS
AgpQueryStack(
    _In_ PDEVICE_OBJECT Stack,
    _In_ const GUID *Type,
    _Out_writes_bytes_(Size) PINTERFACE Interface,
    _In_ USHORT Size)
{
    PIO_STACK_LOCATION IrpSp;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    RtlZeroMemory(Interface, Size);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Stack, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    IrpSp = IoGetNextIrpStackLocation(Irp);
    IrpSp->MinorFunction = IRP_MN_QUERY_INTERFACE;
    IrpSp->Parameters.QueryInterface.InterfaceType = Type;
    IrpSp->Parameters.QueryInterface.Size = Size;
    IrpSp->Parameters.QueryInterface.Version = 1;
    IrpSp->Parameters.QueryInterface.Interface = Interface;
    IrpSp->Parameters.QueryInterface.InterfaceSpecificData = NULL;

    Status = IoCallDriver(Stack, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
NTSTATUS
NTAPI
AgpAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    AGP_TARGET_BUS_INTERFACE_STANDARD Target;
    BUS_INTERFACE_STANDARD Bridge;
    const AGP_CHIPSET *Chipset = NULL;
    PDEVICE_OBJECT Self, Stack;
    PCI_AGP_CAPABILITY Capability;
    PCI_COMMON_HEADER Header;
    PAGP_DEVICE Device;
    UCHAR Offset = 0;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();

    Stack = IoGetAttachedDeviceReference(PhysicalDeviceObject);
    Status = AgpQueryStack(Stack, &GUID_AGP_TARGET_BUS_INTERFACE_STANDARD, (PINTERFACE)&Target, sizeof(Target));
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Stack);
        return STATUS_SUCCESS;
    }
    Status = AgpQueryStack(Stack, &GUID_BUS_INTERFACE_STANDARD, (PINTERFACE)&Bridge, sizeof(Bridge));
    ObDereferenceObject(Stack);
    if (!NT_SUCCESS(Status))
    {
        Target.InterfaceDereference(Target.Context);
        return STATUS_SUCCESS;
    }

    if (Target.GetBusData(Target.Context, PCI_WHICHSPACE_CONFIG, &Header, 0, sizeof(Header)) == sizeof(Header))
    {
        Chipset = AgpFindChipset(Header.VendorID, Header.DeviceID);
        Offset = Header.u.type0.CapabilitiesPtr & ~3;
    }
    for (i = 0; Chipset != NULL && i < AGP_MAX_CAPABILITIES; i++)
    {
        if (Offset < PCI_COMMON_HDR_LENGTH ||
            Target.GetBusData(Target.Context, PCI_WHICHSPACE_CONFIG, &Capability, Offset, sizeof(Capability)) != sizeof(Capability))
        {
            Offset = 0;
            break;
        }
        if (Capability.Header.CapabilityID == PCI_CAPABILITY_ID_AGP)
            break;
        Offset = Capability.Header.Next & ~3;
    }
    if (Chipset == NULL || Offset == 0 || i == AGP_MAX_CAPABILITIES)
    {
        DPRINT1("No AGP support for chipset %04x:%04x\n", Header.VendorID, Header.DeviceID);
        Status = STATUS_SUCCESS;
        goto Release;
    }

    Status = IoCreateDevice(DriverObject, sizeof(AGP_DEVICE), NULL, FILE_DEVICE_BUS_EXTENDER, FILE_DEVICE_SECURE_OPEN, FALSE, &Self);
    if (!NT_SUCCESS(Status))
        goto Release;

    Device = Self->DeviceExtension;
    RtlZeroMemory(Device, sizeof(*Device));
    Device->Self = Self;
    Device->Target = Target;
    Device->Bridge = Bridge;
    Device->Chipset = Chipset;
    Device->Backend = Chipset->Backend;
    Device->Capability = Offset;
    Device->Major = Capability.Major;
    Device->Minor = Capability.Minor;
    IoInitializeRemoveLock(&Device->RemoveLock, TAG_AGP, 0, 0);
    ExInitializeFastMutex(&Device->Lock);
    KeInitializeSpinLock(&Device->HardwareLock);
    InitializeListHead(&Device->Ranges);

    Device->Lower = IoAttachDeviceToDeviceStack(Self, PhysicalDeviceObject);
    if (Device->Lower == NULL)
    {
        IoDeleteDevice(Self);
        Status = STATUS_NO_SUCH_DEVICE;
        goto Release;
    }
    Self->Flags |= Device->Lower->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE | DO_POWER_INRUSH);
    Self->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;

Release:
    Bridge.InterfaceDereference(Bridge.Context);
    Target.InterfaceDereference(Target.Context);
    return Status;
}

static
VOID
NTAPI
AgpUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
    PAGED_CODE();
    ASSERT(DriverObject->DeviceObject == NULL);
}

static
NTSTATUS
AgpComplete(
    _In_ PAGP_DEVICE Device,
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
AgpPass(
    _In_ PAGP_DEVICE Device,
    _In_ PIRP Irp)
{
    NTSTATUS Status;

    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Device->Lower, Irp);
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
NTAPI
AgpDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PAGP_DEVICE Device = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoAcquireRemoveLock(&Device->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    switch (IrpSp->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = STATUS_UNSUCCESSFUL;
            if (IoForwardIrpSynchronously(Device->Lower, Irp))
                Status = Irp->IoStatus.Status;
            if (NT_SUCCESS(Status) && !Device->Ready && NT_SUCCESS(AgpStartAperture(Device)))
            {
                ExAcquireFastMutex(&Device->Lock);
                AgpProgramRate(Device, 0);
                ExReleaseFastMutex(&Device->Lock);
            }
            return AgpComplete(Device, Irp, Status);

        case IRP_MN_QUERY_INTERFACE:
            if (!IsEqualGUID(IrpSp->Parameters.QueryInterface.InterfaceType, &GUID_AGP_BUS_INTERFACE_STANDARD))
                break;
            Status = AgpQueryInterface(Device,
                                       (PAGP_BUS_INTERFACE_STANDARD)IrpSp->Parameters.QueryInterface.Interface,
                                       IrpSp->Parameters.QueryInterface.Size,
                                       IrpSp->Parameters.QueryInterface.Version);
            return AgpComplete(Device, Irp, Status);

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
            if (Device->References != 0)
                return AgpComplete(Device, Irp, STATUS_DEVICE_BUSY);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            AgpStopAperture(Device);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
            IoReleaseRemoveLockAndWait(&Device->RemoveLock, Irp);
            AgpStopAperture(Device);
            Device->Bridge.InterfaceDereference(Device->Bridge.Context);
            Device->Target.InterfaceDereference(Device->Target.Context);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Device->Lower, Irp);
            IoDetachDevice(Device->Lower);
            IoDeleteDevice(DeviceObject);
            return Status;
    }

    return AgpPass(Device, Irp);
}

static
NTSTATUS
NTAPI
AgpDevicePowered(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PAGP_DEVICE Device = Context;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(Device != NULL);

    if (Irp->PendingReturned)
        IoMarkIrpPending(Irp);
    if (NT_SUCCESS(Irp->IoStatus.Status))
        AgpRestoreHardware(Device);
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
    return STATUS_CONTINUE_COMPLETION;
}

static
NTSTATUS
NTAPI
AgpDispatchPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PAGP_DEVICE Device = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    PoStartNextPowerIrp(Irp);
    Status = IoAcquireRemoveLock(&Device->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    if (IrpSp->MinorFunction == IRP_MN_SET_POWER &&
        IrpSp->Parameters.Power.Type == DevicePowerState &&
        IrpSp->Parameters.Power.State.DeviceState == PowerDeviceD0)
    {
        IoMarkIrpPending(Irp);
        IoCopyCurrentIrpStackLocationToNext(Irp);
        IoSetCompletionRoutine(Irp, AgpDevicePowered, Device, TRUE, TRUE, TRUE);
        PoCallDriver(Device->Lower, Irp);
        return STATUS_PENDING;
    }

    IoSkipCurrentIrpStackLocation(Irp);
    Status = PoCallDriver(Device->Lower, Irp);
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
NTAPI
AgpDispatchPass(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PAGP_DEVICE Device = DeviceObject->DeviceExtension;
    NTSTATUS Status = IoAcquireRemoveLock(&Device->RemoveLock, Irp);

    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    return AgpPass(Device, Irp);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    ULONG i;

    UNREFERENCED_PARAMETER(RegistryPath);

    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        DriverObject->MajorFunction[i] = AgpDispatchPass;
    DriverObject->MajorFunction[IRP_MJ_PNP] = AgpDispatchPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = AgpDispatchPower;
    DriverObject->DriverExtension->AddDevice = AgpAddDevice;
    DriverObject->DriverUnload = AgpUnload;
    return STATUS_SUCCESS;
}
