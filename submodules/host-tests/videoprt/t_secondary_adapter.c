/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A secondary head is started and publishes its display interface only once its miniport found it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/videoprt.c"
#include <hostrt.h>
#include <stdlib.h>

static BOOLEAN AdapterMissing;
static ULONG Published, Deleted;
static PDEVICE_OBJECT Created;

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE QueryTable, PVOID Context,
                                      PVOID Environment)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName,
                              DEVICE_TYPE DeviceType, ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                              PDEVICE_OBJECT *DeviceObject)
{
    *DeviceObject = calloc(1, sizeof(DEVICE_OBJECT));
    (*DeviceObject)->DeviceExtension = calloc(1, DeviceExtensionSize);
    Created = *DeviceObject;
    return STATUS_SUCCESS;
}

VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == Created);
    Deleted++;
}

NTSTATUS IntCreateRegistryPath(IN PCUNICODE_STRING DriverRegistryPath, IN ULONG DeviceNumber,
                               OUT PUNICODE_STRING DeviceRegistryPath)
{
    RtlInitUnicodeString(DeviceRegistryPath, NULL);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IntCreateNewRegistryPath(PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IntSetupDeviceSettingsKey(PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension)
{
    return STATUS_SUCCESS;
}

VOID VpInitializeWmi(PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension)
{
}

NTSTATUS NTAPI RtlWriteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName, ULONG ValueType, PVOID ValueData,
                                     ULONG ValueLength)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlDeleteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwCreateKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                           ULONG TitleIndex, PUNICODE_STRING Class, ULONG CreateOptions, PULONG Disposition)
{
    *KeyHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG TitleIndex, ULONG Type, PVOID Data,
                             ULONG DataSize)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING SymbolicLinkName, PUNICODE_STRING DeviceName)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoDeleteSymbolicLink(PUNICODE_STRING SymbolicLinkName)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT DeviceObject, DEVICE_REGISTRY_PROPERTY DeviceProperty,
                                   ULONG BufferLength, PVOID PropertyBuffer, PULONG ResultLength)
{
    *(PULONG)PropertyBuffer = DeviceProperty == DevicePropertyLegacyBusType ? PCIBus : 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQuerySystemInformation(SYSTEM_INFORMATION_CLASS SystemInformationClass, PVOID SystemInformation,
                                        ULONG SystemInformationLength, PULONG ReturnLength)
{
    return STATUS_NOT_IMPLEMENTED;
}

BOOLEAN NTAPI IntVideoPortSetupInterrupt(IN PDEVICE_OBJECT DeviceObject, IN PVIDEO_PORT_DRIVER_EXTENSION DriverExtension,
                                         IN PVIDEO_PORT_CONFIG_INFO ConfigInfo, IN const VP_INTERRUPT_REPORT *BeforeFind)
{
    return TRUE;
}

BOOLEAN NTAPI IntVideoPortSetupTimer(IN PDEVICE_OBJECT DeviceObject, IN PVIDEO_PORT_DRIVER_EXTENSION DriverExtension)
{
    return TRUE;
}

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT PhysicalDeviceObject, CONST GUID *InterfaceClassGuid,
                                         PUNICODE_STRING ReferenceString, PUNICODE_STRING SymbolicLinkName)
{
    RtlInitUnicodeString(SymbolicLinkName, L"\\??\\Display#Test");
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING SymbolicLinkName, BOOLEAN Enable)
{
    HOST_CHECK(Enable);
    Published++;
    return STATUS_SUCCESS;
}

static VP_STATUS NTAPI HwFindAdapter(PVOID HwDeviceExtension, PVOID HwContext, PWSTR ArgumentString,
                                     PVIDEO_PORT_CONFIG_INFO ConfigInfo, PUCHAR Again)
{
    return AdapterMissing ? ERROR_DEV_NOT_EXIST : NO_ERROR;
}

static VOID Run(BOOLEAN Missing)
{
    static DRIVER_OBJECT Driver;
    static VIDEO_PORT_DRIVER_EXTENSION DriverExtension;
    static DEVICE_OBJECT Pdo;
    PVIDEO_PORT_DEVICE_EXTENSION Primary;
    PVIDEO_PORT_DEVICE_EXTENSION Secondary;
    NTSTATUS Status;

    DriverExtension.InitializationData.HwFindAdapter = HwFindAdapter;
    DriverExtension.InitializationData.HwDeviceExtensionSize = 8;
    Primary = calloc(1, sizeof(*Primary) + 8);
    Primary->PhysicalDeviceObject = &Pdo;
    Primary->DriverExtension = &DriverExtension;
    Primary->AdapterInterfaceType = PCIBus;
    AdapterMissing = Missing;
    Published = Deleted = 0;
    Created = NULL;

    Status = VpCreateSecondaryAdapter(&Driver, &DriverExtension, Primary);
    HOST_CHECK_MSG(Created != NULL, "%s: the secondary head was not created", Missing ? "missing" : "found");
    if (Created == NULL)
        return;
    Secondary = Created->DeviceExtension;

    if (Missing)
    {
        HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL, "a missing secondary head fails with 0x%08x", Status);
        HOST_CHECK_MSG(Deleted == 1, "a missing secondary head is deleted");
        HOST_CHECK_MSG(Primary->NumberOfSecondaryDisplays == 0, "a missing secondary head is not counted");
        HOST_CHECK_MSG(VpGetAdapterState(Secondary) == VpAdapterAdded, "a missing secondary head is never started");
        HOST_CHECK_MSG(Published == 0, "a missing secondary head publishes no display interface");
    }
    else
    {
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a found secondary head fails with 0x%08x", Status);
        HOST_CHECK_MSG(Deleted == 0, "a found secondary head is kept");
        HOST_CHECK_MSG(Primary->NumberOfSecondaryDisplays == 1, "a found secondary head is counted");
        HOST_CHECK_MSG(VpGetAdapterState(Secondary) == VpAdapterStarted, "a found secondary head is started");
        HOST_CHECK_MSG(Published == 1, "a found secondary head publishes its display interface once");
    }
    free(Primary);
}

int main(void)
{
    Run(FALSE);
    Run(TRUE);
    return HOST_CHECK_DONE();
}
