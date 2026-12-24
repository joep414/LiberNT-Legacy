/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The root ports have power for long enough to attach and debounce a device before their first reset
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/roothub.c"
#include <hostrt.h>

/* USB 2.0, 7.1.7.3: a device attaches within TSIGATT of its power, and the connection is debounced for TATTDB before a reset */
#define TSIGATT_MS 100
#define TATTDB_MS  100
#define PORTS      2

typedef struct _TEST_CONTROLLER
{
    USBPORT_DEVICE_EXTENSION Extension;
    USBPORT_MINIPORT_INTERFACE Interface;
    DEVICE_OBJECT Fdo;
    ULONG MiniPort;
} TEST_CONTROLLER;

static TEST_CONTROLLER Usb2, Companion;
static ULONG Time, PowerCount, ChirpCount, PoweredAt;
static ULONG HasCompanion, Frees;
static DEVICE_RELATIONS List;

NTSTATUS NTAPI USBPORT_Wait(IN PVOID MiniPortExtension, IN ULONG Milliseconds)
{
    Time += Milliseconds;
    return STATUS_SUCCESS;
}

PDEVICE_RELATIONS NTAPI USBPORT_FindCompanionControllers(IN PDEVICE_OBJECT USB2FdoDevice, IN BOOLEAN IsObRefer, IN BOOLEAN IsFDOsReturned)
{
    HOST_CHECK(USB2FdoDevice == &Usb2.Fdo && IsFDOsReturned && !IsObRefer);
    if (!HasCompanion)
        return NULL;
    List.Count = 1;
    List.Objects[0] = &Companion.Fdo;
    return &List;
}

VOID USBPORT_FreePoolWithTagDbg(IN PVOID P, IN ULONG Tag, IN PCSTR File, IN ULONG Line)
{
    HOST_CHECK(P == &List && Tag == USB_PORT_TAG);
    Frees++;
}

static VOID NTAPI GetRootHubData(PVOID MiniPort, PVOID Data)
{
    ((PUSBPORT_ROOT_HUB_DATA)Data)->NumberOfPorts = PORTS;
}

static MPSTATUS NTAPI SetPortPower(PVOID MiniPort, USHORT Port)
{
    HOST_CHECK(Port >= 1 && Port <= PORTS);
    PowerCount++;
    PoweredAt = Time;
    return MP_STATUS_SUCCESS;
}

static MPSTATUS NTAPI ChirpRootPort(PVOID MiniPort, USHORT Port)
{
    HOST_CHECK(MiniPort == Usb2.Extension.MiniPortExt && Port == ChirpCount + 1);
    HOST_CHECK(PowerCount == (HasCompanion ? 2 * PORTS : PORTS));
    HOST_CHECK_MSG(Time - PoweredAt >= TSIGATT_MS + TATTDB_MS, "port %u is reset %u ms after its power", Port, Time - PoweredAt);
    ChirpCount++;
    return MP_STATUS_SUCCESS;
}

static VOID Initialize(TEST_CONTROLLER *Controller)
{
    memset(Controller, 0, sizeof(*Controller));
    Controller->Fdo.DeviceExtension = &Controller->Extension;
    Controller->Extension.MiniPortInterface = &Controller->Interface;
    Controller->Extension.MiniPortExt = &Controller->MiniPort;
    Controller->Extension.ChirpRootPortLock = -1;
    Controller->Interface.Version = 200;
    Controller->Interface.Packet.RH_GetRootHubData = GetRootHubData;
    Controller->Interface.Packet.RH_SetFeaturePortPower = SetPortPower;
    Controller->Interface.Packet.RH_ChirpRootPort = ChirpRootPort;
}

int main(void)
{
    for (HasCompanion = 0; HasCompanion < 2; HasCompanion++)
    {
        Initialize(&Usb2);
        Initialize(&Companion);
        Frees = Time = PowerCount = ChirpCount = PoweredAt = 0;
        USBPORT_RootHubPowerAndChirpAllCcPorts(&Usb2.Fdo);
        HOST_CHECK(ChirpCount == PORTS && Frees == HasCompanion);
        HOST_CHECK(Usb2.Extension.ChirpRootPortLock == -1);
    }
    return HOST_CHECK_DONE();
}
