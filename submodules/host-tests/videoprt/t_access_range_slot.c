/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     VideoPortGetAccessRanges reports the slot of an adapter, which its miniport uses to read its bus data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/resource.c"
#include <hostrt.h>
#include <stdlib.h>

#define BUS_NUMBER 1

static VIDEO_PORT_DRIVER_EXTENSION DriverExtension;

PVOID NTAPI IoGetDriverObjectExtension(PDRIVER_OBJECT DriverObject, PVOID ClientIdentificationAddress)
{
    return &DriverExtension;
}

static CM_RESOURCE_LIST Memory(ULONG Start)
{
    CM_RESOURCE_LIST List = {0};

    List.Count = 1;
    List.List[0].InterfaceType = PCIBus;
    List.List[0].BusNumber = BUS_NUMBER;
    List.List[0].PartialResourceList.Version = 1;
    List.List[0].PartialResourceList.Revision = 1;
    List.List[0].PartialResourceList.Count = 1;
    List.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeMemory;
    List.List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Start.QuadPart = Start;
    List.List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Length = 0x1000;
    return List;
}

static void CheckSlot(ULONG DeviceNumber, ULONG FunctionNumber, PVIDEO_ACCESS_RANGE Kept)
{
    PVIDEO_PORT_DEVICE_EXTENSION Adapter = calloc(1, sizeof(*Adapter) + 64);
    CM_RESOURCE_LIST Resources = Memory(0xD0000000);
    DRIVER_OBJECT Driver = {0};
    DEVICE_OBJECT Pdo = {0};
    VIDEO_ACCESS_RANGE Range = {0};
    PCI_SLOT_NUMBER Expected = {0};
    ULONG Slot = 0xAAAAAAAA;
    VP_STATUS Status;

    Expected.u.bits.DeviceNumber = DeviceNumber;
    Expected.u.bits.FunctionNumber = FunctionNumber;
    Adapter->DriverObject = &Driver;
    Adapter->PhysicalDeviceObject = &Pdo;
    Adapter->AdapterInterfaceType = PCIBus;
    Adapter->SystemIoBusNumber = BUS_NUMBER;
    Adapter->SystemIoSlotNumber = Expected.u.AsULONG;
    Adapter->AllocatedResources = &Resources;
    Adapter->MiniportAccessRanges = Kept;
    Adapter->MiniportAccessRangeCount = Kept ? 1 : 0;

    Status = VideoPortGetAccessRanges(Adapter->MiniPortDeviceExtension, 0, NULL, 1, &Range, NULL, NULL, &Slot);
    HOST_CHECK_MSG(Status == NO_ERROR, "the ranges are refused with %lu", (unsigned long)Status);
    HOST_CHECK_MSG(Range.RangeStart.QuadPart == 0xD0000000, "the range of the adapter is reported");
    HOST_CHECK_MSG(Slot == Expected.u.AsULONG, "device %lu function %lu is reported in slot 0x%lx, not 0x%lx%s",
                   (unsigned long)DeviceNumber, (unsigned long)FunctionNumber, (unsigned long)Slot,
                   (unsigned long)Expected.u.AsULONG, Kept ? " (kept ranges)" : "");
    free(Adapter);
}

int main(void)
{
    VIDEO_ACCESS_RANGE Kept = {0};

    Kept.RangeStart.QuadPart = 0xD0000000;
    Kept.RangeLength = 0x1000;

    CheckSlot(0, 0, NULL);
    CheckSlot(5, 0, NULL);
    CheckSlot(2, 1, NULL);
    CheckSlot(0, 0, &Kept);
    CheckSlot(5, 0, &Kept);
    return HOST_CHECK_DONE();
}
