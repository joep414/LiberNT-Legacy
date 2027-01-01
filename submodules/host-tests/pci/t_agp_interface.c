/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display function reaches the AGP driver above its bridge, that driver reaches the host bridge, and both survive sleep
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/pci/pdo.c"
#include "drivers/bus/pci/config.c"
#include <ntagp.h>
#include <hostrt.h>

BOOLEAN HasDebuggingDevice;

#define DEVICE_COUNT    6
#define AGP_CAPABILITY  0xA0

typedef struct _TEST_FUNCTION
{
    PDEVICE_OBJECT Pdo;
    PCI_DEVICE Device;
    UCHAR Config[256];
} TEST_FUNCTION;

static TEST_FUNCTION Functions[DEVICE_COUNT];
static TEST_FUNCTION *const HostBridge = &Functions[0], *const AgpBridge = &Functions[1],
                     *const Ethernet = &Functions[2], *const Video = &Functions[3], *const CardBridge = &Functions[4],
                     *const Nested = &Functions[5];
static DRIVER_OBJECT PciDriver, FilterDriver;
static PDEVICE_OBJECT RootFdo, BridgeFdo, NestedFdo, RootLower, Filter;
static ULONG FilterQueries, FilterReferences;
static NTSTATUS FilterStatus;
static USHORT SeenSize, SeenVersion;
static PVOID SeenInterface, SeenData;

static TEST_FUNCTION *FindFunction(ULONG Bus, ULONG Slot)
{
    ULONG i;

    for (i = 0; i < DEVICE_COUNT; i++)
    {
        if (Functions[i].Device.BusNumber == Bus && Functions[i].Device.SlotNumber.u.AsULONG == Slot)
            return &Functions[i];
    }
    return NULL;
}

ULONG NTAPI HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    TEST_FUNCTION *Function = FindFunction(Bus, Slot);

    (void)Type;
    if (Function == NULL || Offset + Length > sizeof(Function->Config))
        return 0;
    RtlCopyMemory(Buffer, Function->Config + Offset, Length);
    return Length;
}

ULONG NTAPI HalSetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    TEST_FUNCTION *Function = FindFunction(Bus, Slot);

    (void)Type;
    if (Function == NULL || Offset + Length > sizeof(Function->Config))
        return 0;
    RtlCopyMemory(Function->Config + Offset, Buffer, Length);
    return Length;
}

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

static NTSTATUS NTAPI PciDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PCOMMON_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status = Irp->IoStatus.Status;

    if (!Extension->IsFDO)
        Status = PdoQueryInterface(DeviceObject, Irp, Stack);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static VOID NTAPI FilterReference(PVOID Context)
{
    HOST_CHECK(Context == Filter);
    FilterReferences++;
}

static NTSTATUS NTAPI FilterDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    HOST_CHECK(DeviceObject == Filter);
    HOST_CHECK(Stack->MinorFunction == IRP_MN_QUERY_INTERFACE);
    HOST_CHECK(IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType, &GUID_AGP_BUS_INTERFACE_STANDARD));
    HOST_CHECK(Irp->IoStatus.Status == STATUS_NOT_SUPPORTED);
    FilterQueries++;
    SeenSize = Stack->Parameters.QueryInterface.Size;
    SeenVersion = Stack->Parameters.QueryInterface.Version;
    SeenInterface = Stack->Parameters.QueryInterface.Interface;
    SeenData = Stack->Parameters.QueryInterface.InterfaceSpecificData;
    if (NT_SUCCESS(FilterStatus))
    {
        PAGP_BUS_INTERFACE_STANDARD Agp = SeenInterface;

        Agp->AgpContext = Filter;
        Agp->InterfaceReference = FilterReference;
        FilterReference(Filter);
    }
    Irp->IoStatus.Status = FilterStatus;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return FilterStatus;
}

static PDEVICE_OBJECT NewFdo(PDEVICE_OBJECT Lower, PPDO_DEVICE_EXTENSION Parent)
{
    PFDO_DEVICE_EXTENSION Extension;
    PDEVICE_OBJECT Fdo;

    IoCreateDevice(&PciDriver, sizeof(*Extension), NULL, FILE_DEVICE_BUS_EXTENDER, 0, FALSE, &Fdo);
    Extension = Fdo->DeviceExtension;
    Extension->Common.IsFDO = TRUE;
    Extension->Common.DeviceObject = Fdo;
    Extension->ParentPdo = Parent;
    Extension->BusRangeEnd = 255;
    InitializeListHead(&Extension->DeviceListHead);
    KeInitializeSpinLock(&Extension->DeviceListLock);
    Extension->Ldo = IoAttachDeviceToDeviceStack(Fdo, Lower);
    return Fdo;
}

static VOID AddFunction(TEST_FUNCTION *Function, PDEVICE_OBJECT Fdo, ULONG Bus, ULONG Device,
                        USHORT Vendor, USHORT Id, UCHAR BaseClass, UCHAR SubClass, UCHAR HeaderType)
{
    PPCI_COMMON_CONFIG Config = (PPCI_COMMON_CONFIG)Function->Config;
    PFDO_DEVICE_EXTENSION FdoExtension = Fdo->DeviceExtension;
    PPDO_DEVICE_EXTENSION Extension;

    Config->VendorID = Vendor;
    Config->DeviceID = Id;
    Config->BaseClass = BaseClass;
    Config->SubClass = SubClass;
    Config->HeaderType = HeaderType;
    IoCreateDevice(&PciDriver, sizeof(*Extension), NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Function->Pdo);
    Extension = Function->Pdo->DeviceExtension;
    Extension->Common.DeviceObject = Function->Pdo;
    Extension->Fdo = Fdo;
    Extension->PciDevice = &Function->Device;
    Function->Device.Pdo = Function->Pdo;
    Function->Device.BusNumber = Bus;
    Function->Device.SlotNumber.u.bits.DeviceNumber = Device;
    RtlCopyMemory(&Function->Device.PciConfig, Config, PCI_COMMON_HDR_LENGTH);
    InsertTailList(&FdoExtension->DeviceListHead, &Function->Device.ListEntry);
}

static VOID SetCapability(TEST_FUNCTION *Function, UCHAR Id)
{
    PPCI_COMMON_CONFIG Config = (PPCI_COMMON_CONFIG)Function->Config;

    Config->Status |= PCI_STATUS_CAPABILITIES_LIST;
    Function->Config[PCI_CAPABILITY_LIST] = AGP_CAPABILITY;
    Function->Config[AGP_CAPABILITY] = Id;
    Function->Config[AGP_CAPABILITY + 1] = 0;
}

static NTSTATUS Query(PDEVICE_OBJECT Pdo, const GUID *Type, USHORT Size, USHORT Version, PVOID Interface, PVOID Data)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    NTSTATUS Status;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack->Parameters.QueryInterface.InterfaceType = Type;
    Stack->Parameters.QueryInterface.Size = Size;
    Stack->Parameters.QueryInterface.Version = Version;
    Stack->Parameters.QueryInterface.Interface = Interface;
    Stack->Parameters.QueryInterface.InterfaceSpecificData = Data;
    Status = PdoQueryInterface(Pdo, Irp, Stack);
    IoFreeIrp(Irp);
    return Status;
}

static VOID TestForward(VOID)
{
    AGP_BUS_INTERFACE_STANDARD Agp = {0};
    ULONG Data;

    FilterStatus = STATUS_SUCCESS;
    HOST_CHECK(Query(Video->Pdo, &GUID_AGP_BUS_INTERFACE_STANDARD, AGP_BUS_INTERFACE_V1_SIZE, AGP_BUS_INTERFACE_V1, &Agp, &Data) == STATUS_SUCCESS);
    HOST_CHECK(FilterQueries == 1 && FilterReferences == 1);
    HOST_CHECK(SeenSize == AGP_BUS_INTERFACE_V1_SIZE && SeenVersion == AGP_BUS_INTERFACE_V1);
    HOST_CHECK(SeenInterface == &Agp && SeenData == &Data);
    HOST_CHECK(Agp.AgpContext == Filter && Agp.InterfaceReference == FilterReference);
    HOST_CHECK(((PPDO_DEVICE_EXTENSION)Video->Pdo->DeviceExtension)->References == 0);

    FilterStatus = STATUS_DEVICE_NOT_READY;
    HOST_CHECK(Query(Video->Pdo, &GUID_AGP_BUS_INTERFACE_STANDARD, sizeof(Agp), AGP_BUS_INTERFACE_V5, &Agp, NULL) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(FilterQueries == 2 && FilterReferences == 1);

    FilterStatus = STATUS_SUCCESS;
    HOST_CHECK(Query(Nested->Pdo, &GUID_AGP_BUS_INTERFACE_STANDARD, sizeof(Agp), AGP_BUS_INTERFACE_V5, &Agp, NULL) == STATUS_SUCCESS);
    HOST_CHECK(FilterQueries == 3);

    HOST_CHECK(Query(Ethernet->Pdo, &GUID_AGP_BUS_INTERFACE_STANDARD, sizeof(Agp), AGP_BUS_INTERFACE_V5, &Agp, NULL) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(Query(CardBridge->Pdo, &GUID_AGP_BUS_INTERFACE_STANDARD, sizeof(Agp), AGP_BUS_INTERFACE_V5, &Agp, NULL) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(Query(AgpBridge->Pdo, &GUID_AGP_BUS_INTERFACE_STANDARD, sizeof(Agp), AGP_BUS_INTERFACE_V5, &Agp, NULL) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(FilterQueries == 3);

    ((PDEVICE_OBJECT)BridgeFdo)->AttachedDevice = NULL;
    HOST_CHECK(Query(Video->Pdo, &GUID_AGP_BUS_INTERFACE_STANDARD, sizeof(Agp), AGP_BUS_INTERFACE_V5, &Agp, NULL) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(FilterQueries == 3);
    ((PDEVICE_OBJECT)BridgeFdo)->AttachedDevice = Filter;
}

static VOID TestTarget(VOID)
{
    AGP_TARGET_BUS_INTERFACE_STANDARD Target = {0};
    PPDO_DEVICE_EXTENSION HostExtension = HostBridge->Pdo->DeviceExtension;
    ULONG Value = 0x12345000, Read = 0;

    HOST_CHECK(Query(AgpBridge->Pdo, &GUID_AGP_TARGET_BUS_INTERFACE_STANDARD, sizeof(Target), 1, &Target, NULL) == STATUS_NOT_SUPPORTED);
    SetCapability(HostBridge, PCI_CAPABILITY_ID_POWER_MANAGEMENT);
    HOST_CHECK(Query(AgpBridge->Pdo, &GUID_AGP_TARGET_BUS_INTERFACE_STANDARD, sizeof(Target), 1, &Target, NULL) == STATUS_NOT_SUPPORTED);
    SetCapability(HostBridge, PCI_CAPABILITY_ID_AGP);
    SetCapability(Ethernet, PCI_CAPABILITY_ID_AGP);
    SetCapability(Video, PCI_CAPABILITY_ID_AGP);

    HOST_CHECK(Query(AgpBridge->Pdo, &GUID_AGP_TARGET_BUS_INTERFACE_STANDARD, sizeof(Target) - 1, 1, &Target, NULL) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Query(AgpBridge->Pdo, &GUID_AGP_TARGET_BUS_INTERFACE_STANDARD, sizeof(Target), 0, &Target, NULL) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(Query(Video->Pdo, &GUID_AGP_TARGET_BUS_INTERFACE_STANDARD, sizeof(Target), 1, &Target, NULL) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(HostExtension->References == 0);

    HOST_CHECK(Query(AgpBridge->Pdo, &GUID_AGP_TARGET_BUS_INTERFACE_STANDARD, sizeof(Target), 1, &Target, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Target.Size == sizeof(Target) && Target.Version == 1 && Target.CapabilityID == PCI_CAPABILITY_ID_AGP);
    HOST_CHECK(HostExtension->References == 1);
    if (Target.SetBusData == NULL)
        return;
    HOST_CHECK(Target.SetBusData(Target.Context, PCI_WHICHSPACE_CONFIG, &Value, 0xB8, sizeof(Value)) == sizeof(Value));
    HOST_CHECK(*(PULONG)&HostBridge->Config[0xB8] == Value && *(PULONG)&AgpBridge->Config[0xB8] == 0);
    HOST_CHECK(Target.GetBusData(Target.Context, PCI_WHICHSPACE_CONFIG, &Read, 0xB8, sizeof(Read)) == sizeof(Read) && Read == Value);
    Target.InterfaceDereference(Target.Context);
    HOST_CHECK(HostExtension->References == 0);
}

static VOID TestSleep(VOID)
{
    PPCI_COMMON_CONFIG Bridge = (PPCI_COMMON_CONFIG)AgpBridge->Config;
    UCHAR Expected[PCI_COMMON_HDR_LENGTH];

    SetCapability(Video, PCI_CAPABILITY_ID_AGP);
    *(PULONG)&Video->Config[AGP_CAPABILITY + 8] = 0x1F000102;
    PciSaveDeviceConfig(&Video->Device);
    *(PULONG)&Video->Config[AGP_CAPABILITY + 8] = 0;
    PciRestoreDeviceConfig(&Video->Device);
    HOST_CHECK(*(PULONG)&Video->Config[AGP_CAPABILITY + 8] == 0x1F000102);

    *(PULONG)&Video->Config[AGP_CAPABILITY + 8] = 0;
    PciSaveDeviceConfig(&Video->Device);
    *(PULONG)&Video->Config[AGP_CAPABILITY + 8] = 0x00000055;
    PciRestoreDeviceConfig(&Video->Device);
    HOST_CHECK(*(PULONG)&Video->Config[AGP_CAPABILITY + 8] == 0x00000055);

    Bridge->u.type1.PrimaryBus = 0;
    Bridge->u.type1.SecondaryBus = 1;
    Bridge->u.type1.SubordinateBus = 2;
    Bridge->u.type1.MemoryBase = 0xFD00;
    Bridge->u.type1.MemoryLimit = 0xFE00;
    Bridge->u.type1.PrefetchBase = 0xE001;
    Bridge->u.type1.PrefetchLimit = 0xE7F1;
    Bridge->u.type1.PrefetchBaseUpper32 = 1;
    Bridge->u.type1.PrefetchLimitUpper32 = 2;
    Bridge->u.type1.IOBaseUpper16 = 3;
    Bridge->u.type1.IOLimitUpper16 = 4;
    Bridge->u.type1.BridgeControl = PCI_ENABLE_BRIDGE_VGA;
    RtlCopyMemory(Expected, AgpBridge->Config, sizeof(Expected));
    PciSaveDeviceConfig(&AgpBridge->Device);
    RtlZeroMemory(AgpBridge->Config + 0x10, 0x24);
    Bridge->u.type1.BridgeControl = 0;
    PciRestoreDeviceConfig(&AgpBridge->Device);
    HOST_CHECK(RtlCompareMemory(Expected, AgpBridge->Config, sizeof(Expected)) == sizeof(Expected));

    RtlZeroMemory(Expected, sizeof(Expected));
    PciSaveDeviceConfig(&Ethernet->Device);
    RtlFillMemory(Ethernet->Config + 0x28, 0x0C, 0x5A);
    PciRestoreDeviceConfig(&Ethernet->Device);
    HOST_CHECK(Ethernet->Config[0x28] == 0x5A && Ethernet->Config[0x33] == 0x5A);
}

int main(void)
{
    PciDriver.MajorFunction[IRP_MJ_PNP] = PciDispatch;
    FilterDriver.MajorFunction[IRP_MJ_PNP] = FilterDispatch;
    IoCreateDevice(&PciDriver, sizeof(COMMON_DEVICE_EXTENSION), NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &RootLower);
    ((PCOMMON_DEVICE_EXTENSION)RootLower->DeviceExtension)->IsFDO = TRUE;
    RootFdo = NewFdo(RootLower, NULL);
    AddFunction(HostBridge, RootFdo, 0, 0, 0x8086, 0x7190, PCI_CLASS_BRIDGE_DEV, PCI_SUBCLASS_BR_HOST, 0);
    AddFunction(AgpBridge, RootFdo, 0, 1, 0x8086, 0x7191, PCI_CLASS_BRIDGE_DEV, PCI_SUBCLASS_BR_PCI_TO_PCI, PCI_BRIDGE_TYPE);
    AddFunction(Ethernet, RootFdo, 0, 9, 0x8086, 0x1229, PCI_CLASS_NETWORK_CTLR, 0, 0);
    BridgeFdo = NewFdo(AgpBridge->Pdo, AgpBridge->Pdo->DeviceExtension);
    IoCreateDevice(&FilterDriver, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Filter);
    IoAttachDeviceToDeviceStack(Filter, AgpBridge->Pdo);
    AddFunction(Video, BridgeFdo, 1, 0, 0x12D2, 0x0019, PCI_CLASS_DISPLAY_CTLR, 0, 0);
    AddFunction(CardBridge, BridgeFdo, 1, 1, 0x3388, 0x0021, PCI_CLASS_BRIDGE_DEV, PCI_SUBCLASS_BR_PCI_TO_PCI, PCI_BRIDGE_TYPE);
    NestedFdo = NewFdo(CardBridge->Pdo, CardBridge->Pdo->DeviceExtension);
    AddFunction(Nested, NestedFdo, 2, 0, 0x12D2, 0x0019, PCI_CLASS_DISPLAY_CTLR, 0, 0);

    TestForward();
    TestTarget();
    TestSleep();
    return HOST_CHECK_DONE();
}
