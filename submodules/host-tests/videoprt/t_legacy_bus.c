/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Legacy miniports find the first internal and ISA bus when the firmware describes neither
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/videoprt.c"
#include <hostrt.h>

static ULONG DescribedBuses;

NTSTATUS NTAPI IoQueryDeviceDescription(PINTERFACE_TYPE BusType, PULONG BusNumber, PCONFIGURATION_TYPE ControllerType, PULONG ControllerNumber,
                                        PCONFIGURATION_TYPE PeripheralType, PULONG PeripheralNumber, PIO_QUERY_DEVICE_ROUTINE CalloutRoutine,
                                        PVOID Context)
{
    return *BusNumber < DescribedBuses ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
}

static BOOLEAN Found(INTERFACE_TYPE Type, ULONG BusNumber, ULONG Described)
{
    ULONG Number = BusNumber;
    BOOLEAN Result;

    DescribedBuses = Described;
    Result = NT_SUCCESS(IntVideoPortEnumBuses(Type, &Number));
    HOST_CHECK(Number == BusNumber);
    return Result;
}

int main(void)
{
    HOST_CHECK(Found(Internal, 0, 0));
    HOST_CHECK(!Found(Internal, 1, 0));
    HOST_CHECK(Found(Isa, 0, 0));
    HOST_CHECK(!Found(Isa, 1, 0));
    HOST_CHECK(!Found(PCIBus, 0, 0));
    HOST_CHECK(Found(Isa, 1, 2));
    HOST_CHECK(Found(PCIBus, 1, 2));
    HOST_CHECK(!Found(PCIBus, 2, 2));
    return HOST_CHECK_DONE();
}
