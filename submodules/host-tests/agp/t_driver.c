/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The AGP filter attaches only where it can help and never stops the bridge from working
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp_machine.h"
#include "agp.c"
#include "chipset.c"
#include "intel.c"
#include "via.c"
#include "sis.c"
#include "amd.c"
#include "generic3.c"
#include "config.c"
#include "rate.c"
#include "gart.c"

#define APERTURE_BYTES  (4UL * 1024 * 1024)

static DRIVER_OBJECT AgpDriver, LowerDriver;
static DRIVER_EXTENSION AgpDriverExtension;
static PDEVICE_OBJECT Pdo;
static LONG TargetReferences, BridgeReferences;
static BOOLEAN HasTarget;
static NTSTATUS LowerStatus;
static ULONG LowerIrps[256], LowerPower;

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT Device, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER Offset, PKEVENT Event, PIO_STATUS_BLOCK IoStatus)
{
    PIRP Irp = IoAllocateIrp(Device->StackSize, FALSE);

    (void)Buffer; (void)Length; (void)Offset;
    IoGetNextIrpStackLocation(Irp)->MajorFunction = (UCHAR)Major;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatus;
    return Irp;
}

static NTSTATUS NTAPI HoldForwarded(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    (void)DeviceObject; (void)Irp; (void)Context;
    return STATUS_MORE_PROCESSING_REQUIRED;
}

BOOLEAN NTAPI IoForwardIrpSynchronously(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, HoldForwarded, NULL, TRUE, TRUE, TRUE);
    IoCallDriver(DeviceObject, Irp);
    return TRUE;
}

static VOID NTAPI DropTarget(PVOID Context) { HOST_CHECK(Context == TargetConfig); TargetReferences--; }
static VOID NTAPI DropBridge(PVOID Context) { HOST_CHECK(Context == BridgeConfig); BridgeReferences--; }

static NTSTATUS NTAPI LowerPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = LowerStatus;

    HOST_CHECK(DeviceObject == Pdo);
    LowerIrps[Stack->MinorFunction]++;
    if (Stack->MinorFunction == IRP_MN_QUERY_INTERFACE)
    {
        Status = Irp->IoStatus.Status;
        if (HasTarget && IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType, &GUID_AGP_TARGET_BUS_INTERFACE_STANDARD))
        {
            PAGP_TARGET_BUS_INTERFACE_STANDARD Target = (PVOID)Stack->Parameters.QueryInterface.Interface;

            Target->Context = TargetConfig;
            Target->GetBusData = GetTarget;
            Target->SetBusData = SetTarget;
            Target->InterfaceDereference = DropTarget;
            TargetReferences++;
            Status = STATUS_SUCCESS;
        }
        else if (IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType, &GUID_BUS_INTERFACE_STANDARD))
        {
            PBUS_INTERFACE_STANDARD Bridge = (PVOID)Stack->Parameters.QueryInterface.Interface;

            Bridge->Context = BridgeConfig;
            Bridge->GetBusData = GetBridge;
            Bridge->InterfaceDereference = DropBridge;
            BridgeReferences++;
            Status = STATUS_SUCCESS;
        }
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS NTAPI LowerPowerDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    (void)DeviceObject;
    LowerPower++;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS Send(UCHAR Major, UCHAR Minor, const GUID *Type, PVOID Interface, USHORT Version)
{
    PDEVICE_OBJECT Top = IoGetAttachedDevice(Pdo);
    PIRP Irp = IoAllocateIrp(Top->StackSize, FALSE);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    NTSTATUS Status;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack->MajorFunction = Major;
    Stack->MinorFunction = Minor;
    if (Major == IRP_MJ_POWER)
    {
        Stack->Parameters.Power.Type = DevicePowerState;
        Stack->Parameters.Power.State.DeviceState = (DEVICE_POWER_STATE)Version;
    }
    else if (Type != NULL)
    {
        Stack->Parameters.QueryInterface.InterfaceType = Type;
        Stack->Parameters.QueryInterface.Interface = Interface;
        Stack->Parameters.QueryInterface.Size = sizeof(AGP_BUS_INTERFACE_STANDARD);
        Stack->Parameters.QueryInterface.Version = Version;
    }
    IoCallDriver(Top, Irp);
    Status = Irp->IoStatus.Status;
    IoFreeIrp(Irp);
    return Status;
}

static NTSTATUS Pnp(UCHAR Minor) { return Send(IRP_MJ_PNP, Minor, NULL, NULL, 0); }

static PAGP_DEVICE Attach(USHORT Vendor, USHORT Id)
{
    static AGP_DEVICE Unused;

    ResetMachine(&Unused, Vendor, Id, APERTURE_BYTES);
    TableLocator = IntelTable;
    LowerStatus = STATUS_SUCCESS;
    HOST_CHECK(AgpDriverExtension.AddDevice(&AgpDriver, Pdo) == STATUS_SUCCESS);
    return Pdo->AttachedDevice ? Pdo->AttachedDevice->DeviceExtension : NULL;
}

static VOID Remove(VOID)
{
    HOST_CHECK(Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(Pdo->AttachedDevice == NULL && AgpDriver.DeviceObject == NULL);
    HOST_CHECK(FramesInUse == 0 && Mappings == 0 && TargetReferences == 0 && BridgeReferences == 0);
}

int main(void)
{
    AGP_BUS_INTERFACE_STANDARD Agp = {0};
    PHYSICAL_ADDRESS Address;
    PAGP_DEVICE Device;
    PVOID Range;

    AgpDriver.DriverExtension = &AgpDriverExtension;
    HOST_CHECK(DriverEntry(&AgpDriver, NULL) == STATUS_SUCCESS);
    LowerDriver.MajorFunction[IRP_MJ_PNP] = LowerPnp;
    LowerDriver.MajorFunction[IRP_MJ_POWER] = LowerPowerDispatch;
    IoCreateDevice(&LowerDriver, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Pdo);

    HOST_CHECK(Attach(0x8086, 0x7190) == NULL && BridgeReferences == 0);
    HasTarget = TRUE;
    HOST_CHECK(Attach(0x8086, 0x1237) == NULL && BridgeReferences == 0 && TargetReferences == 0);
    ResetMachine(&(AGP_DEVICE){0}, 0x8086, 0x7190, APERTURE_BYTES);
    TargetConfig[0xA0] = PCI_CAPABILITY_ID_POWER_MANAGEMENT;
    HOST_CHECK(AgpDriverExtension.AddDevice(&AgpDriver, Pdo) == STATUS_SUCCESS);
    HOST_CHECK(Pdo->AttachedDevice == NULL && BridgeReferences == 0 && TargetReferences == 0);

    Device = Attach(0x8086, 0x7190);
    HOST_CHECK(Device != NULL && TargetReferences == 1 && BridgeReferences == 1);
    if (Device == NULL)
        return HOST_CHECK_DONE();
    HOST_CHECK(Device->Capability == 0xA0 && Device->Major == 1 && Device->Minor == 0);
    HOST_CHECK(Send(IRP_MJ_PNP, IRP_MN_QUERY_INTERFACE, &GUID_AGP_BUS_INTERFACE_STANDARD, &Agp, 1) == STATUS_NOT_SUPPORTED);
    LowerStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL && !Device->Ready && WriteCount == 0);
    LowerStatus = STATUS_SUCCESS;
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && Device->Ready);
    HOST_CHECK((*(PULONG)&MasterConfig[0x4C] & 0x107) == 0x102 && *(PULONG)&MasterConfig[0x4C] == *(PULONG)&TargetConfig[0xA8]);
    HOST_CHECK(Send(IRP_MJ_PNP, IRP_MN_QUERY_INTERFACE, &GUID_AGP_BUS_INTERFACE_STANDARD, &Agp, 4) == STATUS_SUCCESS);
    HOST_CHECK(Agp.AgpContext == Device && (Device->Command & 0x100));
    HOST_CHECK(Send(IRP_MJ_PNP, IRP_MN_QUERY_INTERFACE, &GUID_DEVICE_INTERFACE_ARRIVAL, &Agp, 1) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(LowerIrps[IRP_MN_QUERY_INTERFACE] != 0);

    HOST_CHECK(Agp.ReserveMemory(Agp.AgpContext, 32, MmWriteCombined, &Range, &Address) == STATUS_SUCCESS);
    HOST_CHECK(Agp.CommitMemory(Agp.AgpContext, Range, 32, 0, NULL, &Address) == STATUS_SUCCESS);

    TargetConfig[0x51] = 0;
    *(PULONG)&TargetConfig[0xB8] = *(PULONG)&TargetConfig[0xA8] = *(PULONG)&MasterConfig[0x4C] = 0;
    HOST_CHECK(Send(IRP_MJ_POWER, IRP_MN_SET_POWER, NULL, NULL, PowerDeviceD3) == STATUS_SUCCESS);
    HOST_CHECK(*(PULONG)&TargetConfig[0xB8] == 0);
    HOST_CHECK(Send(IRP_MJ_POWER, IRP_MN_SET_POWER, NULL, NULL, PowerDeviceD0) == STATUS_SUCCESS);
    HOST_CHECK(*(PULONG)&TargetConfig[0xB8] == Device->TablePhysical.LowPart && (TargetConfig[0x51] & 2));
    HOST_CHECK(*(PULONG)&MasterConfig[0x4C] == Device->Command && LowerPower == 2);

    LowerIrps[IRP_MN_QUERY_REMOVE_DEVICE] = 0;
    HOST_CHECK(Pnp(IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_DEVICE_BUSY && LowerIrps[IRP_MN_QUERY_REMOVE_DEVICE] == 0);
    HOST_CHECK(Pnp(IRP_MN_QUERY_STOP_DEVICE) == STATUS_DEVICE_BUSY);
    HOST_CHECK(Agp.ReleaseMemory(Agp.AgpContext, Range) == STATUS_SUCCESS);
    Agp.InterfaceDereference(Agp.AgpContext);
    HOST_CHECK(Pnp(IRP_MN_QUERY_STOP_DEVICE) == STATUS_SUCCESS && Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(!Device->Ready && FramesInUse == 0);
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && Device->Ready);
    HOST_CHECK(Pnp(IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS && LowerIrps[IRP_MN_QUERY_REMOVE_DEVICE] == 1);
    Remove();

    Device = Attach(0x8086, 0x7190);
    FlushBroken = TRUE;
    HOST_CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && !Device->Ready && FramesInUse == 0);
    HOST_CHECK(Send(IRP_MJ_PNP, IRP_MN_QUERY_INTERFACE, &GUID_AGP_BUS_INTERFACE_STANDARD, &Agp, 1) == STATUS_NOT_SUPPORTED);
    Remove();
    return HOST_CHECK_DONE();
}
