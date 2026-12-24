/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An EHCI root port goes to the companion controller only for a device that is not high speed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbehci/usbehci.c"
#include "drivers/usb/usbehci/iso.c"
#include "drivers/usb/usbehci/roothub.c"
#include <hostrt.h>

/* USB 2.0, 7.1.7.5: TDRSTR, the time a root port drives a reset */
#define ROOT_PORT_RESET_MS 50

#define LINE_SE0 0
#define LINE_K   1
#define LINE_J   2

typedef enum _TEST_DEVICE
{
    LowSpeed,
    FullSpeed,
    HighSpeed
} TEST_DEVICE;

static EHCI_HW_REGISTERS Registers;
static EHCI_EXTENSION Extension;
static TEST_DEVICE Device;
static ULONG ResetTime, LastResetTime, Resets;

NTSTATUS NTAPI USBPORT_RegisterUSBPortDriver(PDRIVER_OBJECT DriverObject, ULONG Version, PUSBPORT_REGISTRATION_PACKET Packet)
{
    return STATUS_SUCCESS;
}

ULONG NTAPI USBPORT_GetHciMn(VOID)
{
    return USBPORT_HCI_MN;
}

static EHCI_PORT_STATUS_CONTROL Port(VOID)
{
    EHCI_PORT_STATUS_CONTROL PortSC;

    PortSC.AsULONG = Registers.PortControl[0].AsULONG;
    return PortSC;
}

static VOID Pass(ULONG Milliseconds)
{
    if (Port().PortReset)
        ResetTime += Milliseconds;
}

/* The controller ends a reset: only a high-speed device that was reset for long enough gets its port enabled */
VOID NTAPI KeStallExecutionProcessor(ULONG MicroSeconds)
{
    EHCI_PORT_STATUS_CONTROL PortSC = Port();

    if (PortSC.PortReset || !ResetTime)
        return;
    PortSC.PortEnabledDisabled = Device == HighSpeed && ResetTime >= ROOT_PORT_RESET_MS;
    Registers.PortControl[0].AsULONG = PortSC.AsULONG;
    LastResetTime = ResetTime;
    ResetTime = 0;
    Resets++;
}

static NTSTATUS NTAPI Wait(PVOID MiniportExtension, ULONG Milliseconds)
{
    Pass(Milliseconds);
    return STATUS_SUCCESS;
}

static ULONG NTAPI RequestAsyncCallback(PVOID MiniportExtension, ULONG Milliseconds, PVOID Context, SIZE_T Length, ASYNC_TIMER_CALLBACK *Callback)
{
    Pass(Milliseconds);
    Callback(MiniportExtension, Context);
    return 0;
}

static ULONG NTAPI InvalidateRootHub(PVOID MiniportExtension)
{
    return 0;
}

static VOID Connect(TEST_DEVICE Speed)
{
    static DRIVER_OBJECT DriverObject;
    static UNICODE_STRING Path;
    EHCI_PORT_STATUS_CONTROL PortSC;

    memset(&Extension, 0, sizeof(Extension));
    memset(&Registers, 0, sizeof(Registers));
    DriverEntry(&DriverObject, &Path);
    RegPacket.UsbPortWait = Wait;
    RegPacket.UsbPortRequestAsyncCallback = RequestAsyncCallback;
    RegPacket.UsbPortInvalidateRootHub = InvalidateRootHub;
    Extension.OperationalRegs = &Registers;
    Extension.NumberOfPorts = 1;
    Device = Speed;
    ResetTime = LastResetTime = Resets = 0;
    PortSC.AsULONG = 0;
    PortSC.PortPower = 1;
    PortSC.CurrentConnectStatus = 1;
    PortSC.LineStatus = Speed == LowSpeed ? LINE_K : LINE_J;
    Registers.PortControl[0].AsULONG = PortSC.AsULONG;
}

static VOID SetPort(BOOLEAN Enabled, BOOLEAN Suspended, ULONG Line)
{
    EHCI_PORT_STATUS_CONTROL PortSC = Port();

    PortSC.PortEnabledDisabled = Enabled;
    PortSC.Suspend = Suspended;
    PortSC.LineStatus = Line;
    Registers.PortControl[0].AsULONG = PortSC.AsULONG;
}

/* EHCI 1.0, 2.3.9: the line status says nothing about the device while the port is enabled */
static VOID TestLineStatus(VOID)
{
    USB_PORT_STATUS_AND_CHANGE Status;
    ULONG Line, Suspended, Before;

    for (Suspended = 0; Suspended < 2; Suspended++)
    {
        for (Line = LINE_SE0; Line <= LINE_J; Line++)
        {
            Connect(HighSpeed);
            SetPort(TRUE, (BOOLEAN)Suspended, Line);
            Before = Port().AsULONG;
            HOST_CHECK(EHCI_RH_GetPortStatus(&Extension, 1, &Status) == MP_STATUS_SUCCESS);
            HOST_CHECK_MSG(Port().PortOwner == 0, "a high-speed device goes to the companion controller, suspended %u, line %u", Suspended, Line);
            HOST_CHECK_MSG(Port().AsULONG == Before, "a query writes the port: %x, was %x", Port().AsULONG, Before);
            HOST_CHECK_MSG(Status.PortStatus.Usb20PortStatus.CurrentConnectStatus && Status.PortStatus.Usb20PortStatus.PortEnabledDisabled &&
                           Status.PortStatus.Usb20PortStatus.HighSpeedDeviceAttached,
                           "a high-speed device is reported as %x, suspended %u, line %u", Status.AsUlong32, Suspended, Line);
            HOST_CHECK(Status.PortStatus.Usb20PortStatus.Suspend == Suspended);
        }
    }
}

static VOID TestProbe(TEST_DEVICE Speed)
{
    Connect(Speed);
    HOST_CHECK(EHCI_RH_ChirpRootPort(&Extension, 1) == MP_STATUS_SUCCESS);
    HOST_CHECK_MSG(Port().PortOwner == (Speed != HighSpeed), "speed %u: the probe leaves the port with owner %u", Speed, Port().PortOwner);
    HOST_CHECK(!Port().PortReset && !Port().PortEnabledDisabled);
    HOST_CHECK(Resets == (Speed != LowSpeed));
    if (Resets)
        HOST_CHECK_MSG(LastResetTime >= ROOT_PORT_RESET_MS, "the probe resets the port for %u ms", LastResetTime);
}

static VOID TestHubReset(TEST_DEVICE Speed)
{
    USB_PORT_STATUS_AND_CHANGE Status;

    Connect(Speed);
    HOST_CHECK(EHCI_RH_GetPortStatus(&Extension, 1, &Status) == MP_STATUS_SUCCESS);
    HOST_CHECK(Status.PortStatus.Usb20PortStatus.CurrentConnectStatus && Status.PortChange.Usb20PortChange.ConnectStatusChange);
    HOST_CHECK(EHCI_RH_SetFeaturePortReset(&Extension, 1) == MP_STATUS_SUCCESS);
    HOST_CHECK(Resets == 1 && LastResetTime >= ROOT_PORT_RESET_MS);
    HOST_CHECK_MSG(Port().PortOwner == (Speed != HighSpeed), "speed %u: the reset leaves the port with owner %u", Speed, Port().PortOwner);
    HOST_CHECK(Port().PortEnabledDisabled == (Speed == HighSpeed));
    HOST_CHECK(EHCI_RH_GetPortStatus(&Extension, 1, &Status) == MP_STATUS_SUCCESS);
    HOST_CHECK(Status.PortStatus.Usb20PortStatus.HighSpeedDeviceAttached == (Speed == HighSpeed));
    HOST_CHECK(Status.PortChange.Usb20PortChange.ResetChange);
}

int main(void)
{
    ULONG Speed;

    TestLineStatus();
    for (Speed = LowSpeed; Speed <= HighSpeed; Speed++)
    {
        TestProbe(Speed);
        TestHubReset(Speed);
    }
    return HOST_CHECK_DONE();
}
