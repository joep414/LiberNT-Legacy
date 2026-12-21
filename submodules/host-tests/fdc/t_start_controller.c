/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The floppy controller finds its ports and drives from what the firmware reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <wchar.h>
#include <stdio.h>
#define _swprintf FdcSwprintf
#include "drivers/storage/floppy/floppy/floppy.c"
#include <hostrt.h>

#define TREE_PORT 0x3F0

static UCHAR Types;
static ULONG cCmosReads, CmosLength, cConnected, cTreeQueries, cDevices;
static BOOLEAN bTree;
static DEVICE_OBJECT Devices[MAX_DRIVES_PER_CONTROLLER];
static DMA_ADAPTER Adapter;

ULONG NTAPI HalGetBusDataByOffset(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(BusDataType == Cmos && BusNumber == 0 && SlotNumber == 0x10 && Offset == 0 && Length == 1);
    cCmosReads++;
    *(PUCHAR)Buffer = Types;
    return CmosLength;
}

BOOLEAN NTAPI HalTranslateBusAddress(INTERFACE_TYPE InterfaceType, ULONG BusNumber, PHYSICAL_ADDRESS BusAddress, PULONG AddressSpace, PPHYSICAL_ADDRESS TranslatedAddress)
{
    *TranslatedAddress = BusAddress;
    return TRUE;
}

PADAPTER_OBJECT NTAPI HalGetAdapter(PDEVICE_DESCRIPTION DeviceDescription, PULONG NumberOfMapRegisters)
{
    HOST_CHECK(DeviceDescription->DmaChannel == 2 && DeviceDescription->InterfaceType == Isa);
    return &Adapter;
}

NTSTATUS NTAPI IoQueryDeviceDescription(PINTERFACE_TYPE BusType, PULONG BusNumber, PCONFIGURATION_TYPE ControllerType, PULONG ControllerNumber,
                                        PCONFIGURATION_TYPE PeripheralType, PULONG PeripheralNumber, PIO_QUERY_DEVICE_ROUTINE CalloutRoutine, PVOID Context)
{
    static struct { KEY_VALUE_FULL_INFORMATION Info; CM_FULL_RESOURCE_DESCRIPTOR Full; } Controller;
    static struct
    {
        KEY_VALUE_FULL_INFORMATION Info;
        union
        {
            CM_FULL_RESOURCE_DESCRIPTOR Full;
            UCHAR Bytes[sizeof(CM_FULL_RESOURCE_DESCRIPTOR) + sizeof(CM_FLOPPY_DEVICE_DATA)];
        };
    } Peripheral;
    PKEY_VALUE_FULL_INFORMATION ControllerInfo[IoQueryDeviceMaxData] = {0}, PeripheralInfo[IoQueryDeviceMaxData] = {0};
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = Controller.Full.PartialResourceList.PartialDescriptors;

    cTreeQueries++;
    if (!bTree)
        return STATUS_OBJECT_NAME_NOT_FOUND;

    Controller.Info.DataOffset = (ULONG)((PUCHAR)&Controller.Full - (PUCHAR)&Controller);
    Controller.Full.PartialResourceList.Count = 1;
    Descriptor->Type = CmResourceTypePort;
    Descriptor->u.Port.Start.QuadPart = TREE_PORT;
    Descriptor->u.Port.Length = 8;
    Peripheral.Info.DataOffset = (ULONG)((PUCHAR)&Peripheral.Full - (PUCHAR)&Peripheral);
    Peripheral.Full.PartialResourceList.Count = 1;
    Descriptor = Peripheral.Full.PartialResourceList.PartialDescriptors;
    Descriptor->Type = CmResourceTypeDeviceSpecific;
    ((PCM_FLOPPY_DEVICE_DATA)(Descriptor + 1))->ReadWriteGapLength = 0x77;
    ControllerInfo[IoQueryDeviceConfigurationData] = &Controller.Info;
    PeripheralInfo[IoQueryDeviceConfigurationData] = &Peripheral.Info;
    return CalloutRoutine(Context, NULL, Isa, 0, NULL, DiskController, 0, ControllerInfo, FloppyDiskPeripheral, 0, PeripheralInfo);
}

NTSTATUS NTAPI IoConnectInterrupt(PKINTERRUPT *InterruptObject, PKSERVICE_ROUTINE ServiceRoutine, PVOID ServiceContext, PKSPIN_LOCK SpinLock, ULONG Vector,
                                  KIRQL Irql, KIRQL SynchronizeIrql, KINTERRUPT_MODE InterruptMode, BOOLEAN ShareVector, KAFFINITY Affinity, BOOLEAN FloatingSave)
{
    HOST_CHECK(Vector == 0x36 && Irql == 5 && InterruptMode == Latched && Affinity == 1);
    cConnected++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG Size, PUNICODE_STRING Name, DEVICE_TYPE Type, ULONG Characteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject)
{
    HOST_CHECK(cDevices < RTL_NUMBER_OF(Devices));
    *DeviceObject = &Devices[cDevices++];
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout) { return STATUS_SUCCESS; }
int _cdecl _swprintf(const WCHAR *Buffer, ...) { return 0; }
NTSTATUS NTAPI HwConfigure(PCONTROLLER_INFO p, BOOLEAN Eis, BOOLEAN Efifo, BOOLEAN Poll, UCHAR FifoThreshold, UCHAR Pretrk) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwGetVersion(PCONTROLLER_INFO p) { return VERSION_ENHANCED; }
NTSTATUS NTAPI HwReset(PCONTROLLER_INFO p) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwSenseInterruptStatus(PCONTROLLER_INFO p) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwSetDataRate(PCONTROLLER_INFO p, UCHAR DataRate) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwSpecify(PCONTROLLER_INFO p, UCHAR HeadLoadTime, UCHAR HeadUnloadTime, UCHAR StepRateTime, BOOLEAN NonDma) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwRecalibrate(PDRIVE_INFO p) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwRecalibrateResult(PCONTROLLER_INFO p) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwTurnOnMotor(PDRIVE_INFO p) { return STATUS_SUCCESS; }
NTSTATUS NTAPI RWDetermineMediaType(PDRIVE_INFO DriveInfo, BOOLEAN OneShot) { return STATUS_UNRECOGNIZED_MEDIA; }

static PCONTROLLER_INFO Start(const char *What, ULONG Port, ULONG Length)
{
    static FDC_FDO_EXTENSION Extension;
    DEVICE_OBJECT Fdo = { .DeviceExtension = &Extension };
    struct { CM_RESOURCE_LIST List; CM_PARTIAL_RESOURCE_DESCRIPTOR More[3]; } Resources = { .List.Count = 1 };
    PCM_PARTIAL_RESOURCE_DESCRIPTOR p = Resources.List.List[0].PartialResourceList.PartialDescriptors;

    Resources.List.List[0].PartialResourceList.Count = 4;
    p[0].Type = p[1].Type = CmResourceTypePort;
    p[0].u.Port.Start.QuadPart = Port;
    p[0].u.Port.Length = Length;
    p[1].u.Port.Start.QuadPart = (Port & ~7) + 7;
    p[1].u.Port.Length = 1;
    p[2].Type = CmResourceTypeInterrupt;
    p[2].Flags = CM_RESOURCE_INTERRUPT_LATCHED;
    p[2].u.Interrupt.Vector = 0x36;
    p[2].u.Interrupt.Level = 5;
    p[2].u.Interrupt.Affinity = 1;
    p[3].Type = CmResourceTypeDma;
    p[3].u.Dma.Channel = 2;

    memset(&Extension, 0, sizeof(Extension));
    HOST_CHECK_MSG(StartController(&Fdo, &Resources.List, &Resources.List) == STATUS_SUCCESS, "%s", What);
    return Extension.ControllerInfo;
}

static VOID Reset(UCHAR NewTypes)
{
    memset(gControllerInfo, 0, sizeof(gControllerInfo));
    memset(Devices, 0, sizeof(Devices));
    gNumberOfControllers = 0;
    gControllersQueried = FALSE;
    cCmosReads = cConnected = cTreeQueries = cDevices = 0;
    CmosLength = 1;
    bTree = FALSE;
    Types = NewTypes;
}

static VOID TestCmos(const char *What, UCHAR NewTypes, UCHAR cDrives, UCHAR FirstUnit, UCHAR FirstGap, UCHAR SecondGap)
{
    PCONTROLLER_INFO p;

    Reset(NewTypes);
    p = Start(What, 0x3F2, 4);
    HOST_CHECK_MSG(cCmosReads == 1 && cTreeQueries == 1, "%s", What);
    HOST_CHECK_MSG(!!p == !!cDrives && cConnected == !!cDrives && cDevices == cDrives, "%s: %u devices", What, cDevices);
    if (!p)
        return;
    HOST_CHECK_MSG(p->NumberOfDrives == cDrives && p->BaseAddress == (PUCHAR)0x3F0, "%s: %u drives", What, p->NumberOfDrives);
    HOST_CHECK_MSG(p->DriveInfo[0].UnitNumber == FirstUnit && p->DriveInfo[0].FloppyDeviceData.ReadWriteGapLength == FirstGap, "%s", What);
    HOST_CHECK_MSG(p->DriveInfo[0].ControllerInfo == p && p->DriveInfo[0].FloppyDeviceData.HeadSettleTime == 15, "%s", What);
    if (cDrives > 1)
        HOST_CHECK_MSG(p->DriveInfo[1].UnitNumber == 1 && p->DriveInfo[1].FloppyDeviceData.ReadWriteGapLength == SecondGap, "%s", What);
}

int main(void)
{
    PCONTROLLER_INFO p;

    TestCmos("one 1.44 MB drive", 0x40, 1, 0, 0x1B, 0);
    TestCmos("1.44 MB and 1.2 MB", 0x42, 2, 0, 0x1B, 0x1B);
    TestCmos("360 KB and 720 KB", 0x13, 2, 0, 0x2A, 0x2A);
    TestCmos("2.88 MB", 0x60, 1, 0, 0x1B, 0);
    TestCmos("second drive only", 0x04, 1, 1, 0x1B, 0);
    TestCmos("no drive", 0x00, 0, 0, 0, 0);
    TestCmos("unknown types", 0xF7, 0, 0, 0, 0);

    Reset(0x40);
    CmosLength = 0;
    HOST_CHECK(!Start("no CMOS", 0x3F0, 6) && !cConnected);

    Reset(0x40);
    HOST_CHECK(!Start("secondary controller", 0x370, 6) && !cConnected);
    p = Start("primary controller after it", 0x3F0, 6);
    HOST_CHECK(p && p->NumberOfDrives == 1 && cCmosReads == 1);

    Reset(0x44);
    bTree = TRUE;
    p = Start("firmware tree", 0x3F0, 6);
    HOST_CHECK(p && !cCmosReads && p->NumberOfDrives == 1 && p->DriveInfo[0].FloppyDeviceData.ReadWriteGapLength == 0x77);
    return HOST_CHECK_DONE();
}
