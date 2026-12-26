/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A software device created under the root is configured from the driver database, a root device is not
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpdrvdb.c"
#include <hostrt.h>

PDEVICE_NODE IopRootDeviceNode;
static DRIVER_OBJECT SoftwareDeviceDriver, RootDriver, BusDriver;
static BOOLEAN Firmware;
static int LookedUp;

BOOLEAN PnpSwIsDevice(_In_ PDEVICE_OBJECT DeviceObject)
{
    return DeviceObject->DriverObject == &SoftwareDeviceDriver;
}

NTSTATUS NTAPI IopCreateDeviceKeyPath(_In_ PCUNICODE_STRING RegistryPath, _In_ ULONG CreateOptions,
                                      _Out_ PHANDLE Handle)
{
    (void)RegistryPath; (void)CreateOptions;
    *Handle = (HANDLE)1;
    return STATUS_SUCCESS;
}

BOOLEAN PnpRootIsFirmwareDevice(_In_ HANDLE InstanceKey)
{
    HOST_CHECK(InstanceKey == (HANDLE)1);
    return Firmware;
}

NTSTATUS NTAPI IopGetRegistryValue(IN HANDLE Handle, IN PWSTR ValueName, OUT PKEY_VALUE_FULL_INFORMATION *Information)
{
    (void)Handle; (void)ValueName; (void)Information;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

/* The device has no service, so the next key opened is the driver database */
NTSTATUS NTAPI IopOpenRegistryKeyEx(PHANDLE KeyHandle, HANDLE ParentKey, PUNICODE_STRING Name, ACCESS_MASK DesiredAccess)
{
    (void)ParentKey; (void)Name; (void)DesiredAccess;
    ++LookedUp;
    *KeyHandle = NULL;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwClose(_In_ HANDLE Handle)
{
    HOST_CHECK(Handle == (HANDLE)1);
    return STATUS_SUCCESS;
}

static int Configure(PDEVICE_NODE Parent, PDRIVER_OBJECT PdoDriver)
{
    static DEVICE_NODE Node;
    static DEVICE_OBJECT Pdo;
    RtlZeroMemory(&Node, sizeof(Node));
    RtlZeroMemory(&Pdo, sizeof(Pdo));
    Pdo.DriverObject = PdoDriver;
    Node.Parent = Parent;
    Node.PhysicalDeviceObject = &Pdo;
    RtlInitUnicodeString(&Node.InstancePath, L"SWD\\RemoteDisplayEnum\\RdpVdd_RemoteDisplay&SessionId_0001");
    LookedUp = 0;
    HOST_CHECK(!IopConfigureDeviceFromDriverDatabase(&Node));
    return LookedUp;
}

int main(void)
{
    static DEVICE_NODE Root, Bus;
    IopRootDeviceNode = &Root;
    Bus.Parent = &Root;

    HOST_CHECK_MSG(Configure(&Root, &SoftwareDeviceDriver) == 1,
                   "a software device created under the root is not looked up in the driver database");
    HOST_CHECK_MSG(Configure(&Root, &RootDriver) == 0,
                   "a device user mode created under the root is looked up in the driver database");
    Firmware = TRUE;
    HOST_CHECK_MSG(Configure(&Root, &RootDriver) == 1,
                   "a device the firmware reported under the root is not looked up in the driver database");
    Firmware = FALSE;
    HOST_CHECK_MSG(Configure(&Bus, &BusDriver) == 1, "a device a bus reported is not looked up in the driver database");
    return HOST_CHECK_DONE();
}
