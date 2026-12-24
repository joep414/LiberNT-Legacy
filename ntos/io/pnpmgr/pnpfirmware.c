/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Root devices for the ISA hardware the loader found on a PC without ACPI
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

typedef struct _PI_FIRMWARE_DEVICE
{
    CONFIGURATION_TYPE Type;
    PCWSTR DeviceId;
} PI_FIRMWARE_DEVICE;

static const PI_FIRMWARE_DEVICE PiFirmwareDevices[] =
{
    { SerialController,   L"*PNP0501" },
    { ParallelController, L"*PNP0400" },
    { DiskController,     L"*PNP0700" },
    { KeyboardController, L"*PNP0303" },
    { PointerController,  L"*PNP0F03" },
};

#define PI_FIRMWARE_BUS             "ISA"
#define PI_FIRMWARE_IDENTIFIED      L"FirmwareIdentified"
#define PI_FIRMWARE_PHANTOM         L"Phantom"
#define PI_FIRMWARE_ID_CHARS        16
#define PI_FIRMWARE_MAX_INSTANCES   10000
#define PI_FIRMWARE_NAME_CHARS      256

/* PRIVATE FUNCTIONS **********************************************************/

CODE_SEG("INIT")
static
VOID
PiSetFirmwareFlag(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _In_ ULONG Value)
{
    UNICODE_STRING ValueName;

    RtlInitUnicodeString(&ValueName, Name);
    ZwSetValueKey(Key, &ValueName, 0, REG_DWORD, &Value, sizeof(Value));
}

/* What an earlier start found is only a record until this start finds it again */
CODE_SEG("INIT")
static
VOID
PiForgetFirmwareInstances(
    _In_ HANDLE DeviceKey)
{
    UCHAR Buffer[sizeof(KEY_BASIC_INFORMATION) + PI_FIRMWARE_NAME_CHARS * sizeof(WCHAR)];
    PKEY_BASIC_INFORMATION Information = (PKEY_BASIC_INFORMATION)Buffer;
    UNICODE_STRING Name;
    HANDLE InstanceKey;
    NTSTATUS Status;
    ULONG Index, Length;

    for (Index = 0; ; Index++)
    {
        Status = ZwEnumerateKey(DeviceKey, Index, KeyBasicInformation, Information, sizeof(Buffer), &Length);
        if (Status == STATUS_BUFFER_OVERFLOW) continue;
        if (!NT_SUCCESS(Status)) break;

        Name.Buffer = Information->Name;
        Name.Length = (USHORT)Information->NameLength;
        Name.MaximumLength = Name.Length;

        if (!NT_SUCCESS(IopOpenRegistryKeyEx(&InstanceKey, DeviceKey, &Name, KEY_ALL_ACCESS))) continue;
        if (PnpRootIsFirmwareDevice(InstanceKey)) PiSetFirmwareFlag(InstanceKey, PI_FIRMWARE_PHANTOM, 1);
        ZwClose(InstanceKey);
    }
}

/* The first number from Number on that no device of another origin holds */
CODE_SEG("INIT")
static
NTSTATUS
PiOpenFirmwareInstance(
    _In_ HANDLE DeviceKey,
    _Inout_ PULONG Number,
    _Out_ PHANDLE InstanceKey)
{
    UNICODE_STRING Name;
    ULONG Disposition;
    NTSTATUS Status;
    WCHAR Digits[5];

    while (*Number < PI_FIRMWARE_MAX_INSTANCES)
    {
        RtlStringCchPrintfW(Digits, RTL_NUMBER_OF(Digits), L"%04lu", (*Number)++);
        RtlInitUnicodeString(&Name, Digits);

        Status = IopCreateRegistryKeyEx(InstanceKey, DeviceKey, &Name, KEY_ALL_ACCESS,
                                        REG_OPTION_NON_VOLATILE, &Disposition);
        if (!NT_SUCCESS(Status)) return Status;

        if (Disposition == REG_CREATED_NEW_KEY || PnpRootIsFirmwareDevice(*InstanceKey)) return STATUS_SUCCESS;

        ZwClose(*InstanceKey);
    }

    *InstanceKey = NULL;
    return STATUS_NO_MORE_ENTRIES;
}

CODE_SEG("INIT")
static
VOID
PiSetFirmwareResources(
    _In_ HANDLE InstanceKey,
    _In_ PCONFIGURATION_COMPONENT_DATA Component)
{
    UNICODE_STRING LogConfName = RTL_CONSTANT_STRING(L"LogConf");
    UNICODE_STRING BootConfigName = RTL_CONSTANT_STRING(L"BootConfig");
    PCM_PARTIAL_RESOURCE_LIST Source = Component->ConfigurationData;
    ULONG Length = Component->ComponentEntry.ConfigurationDataLength;
    PCM_RESOURCE_LIST List;
    HANDLE LogConfKey;
    ULONG Size;

    if (Source == NULL ||
        Length < FIELD_OFFSET(CM_PARTIAL_RESOURCE_LIST, PartialDescriptors) ||
        Source->Count == 0 ||
        Source->Count > (Length - FIELD_OFFSET(CM_PARTIAL_RESOURCE_LIST, PartialDescriptors)) /
                        sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR))
    {
        return;
    }

    Length = FIELD_OFFSET(CM_PARTIAL_RESOURCE_LIST, PartialDescriptors) +
             Source->Count * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR);
    Size = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList) + Length;

    List = ExAllocatePoolZero(PagedPool, Size, TAG_IO);
    if (List == NULL) return;

    List->Count = 1;
    List->List[0].InterfaceType = Isa;
    List->List[0].BusNumber = 0;
    RtlCopyMemory(&List->List[0].PartialResourceList, Source, Length);

    if (NT_SUCCESS(IopCreateRegistryKeyEx(&LogConfKey, InstanceKey, &LogConfName, KEY_ALL_ACCESS,
                                          REG_OPTION_NON_VOLATILE, NULL)))
    {
        ZwSetValueKey(LogConfKey, &BootConfigName, 0, REG_RESOURCE_LIST, List, Size);
        ZwClose(LogConfKey);
    }

    ExFreePoolWithTag(List, TAG_IO);
}

CODE_SEG("INIT")
static
VOID
PiRecordFirmwareDevice(
    _In_ HANDLE DeviceKey,
    _Inout_ PULONG Number,
    _In_ PCWSTR DeviceId,
    _In_ PCONFIGURATION_COMPONENT_DATA Component)
{
    UNICODE_STRING HardwareIdName = RTL_CONSTANT_STRING(L"HardwareID");
    WCHAR HardwareId[PI_FIRMWARE_ID_CHARS] = { UNICODE_NULL };
    HANDLE InstanceKey;

    if (!NT_SUCCESS(PiOpenFirmwareInstance(DeviceKey, Number, &InstanceKey))) return;

    /* The zeroed rest of the buffer ends the list */
    RtlStringCchCopyW(HardwareId, RTL_NUMBER_OF(HardwareId) - 1, DeviceId);
    ZwSetValueKey(InstanceKey,
                  &HardwareIdName,
                  0,
                  REG_MULTI_SZ,
                  HardwareId,
                  (ULONG)(wcslen(HardwareId) + 2) * sizeof(WCHAR));

    PiSetFirmwareResources(InstanceKey, Component);
    PiSetFirmwareFlag(InstanceKey, PI_FIRMWARE_IDENTIFIED, 1);
    PiSetFirmwareFlag(InstanceKey, PI_FIRMWARE_PHANTOM, 0);
    ZwClose(InstanceKey);
}

CODE_SEG("INIT")
static
PCONFIGURATION_COMPONENT_DATA
PiFindFirmwareBus(
    _In_opt_ PCONFIGURATION_COMPONENT_DATA Root)
{
    PCONFIGURATION_COMPONENT_DATA Bus;

    for (Bus = Root ? Root->Child : NULL; Bus != NULL; Bus = Bus->Sibling)
    {
        if (Bus->ComponentEntry.Type == MultiFunctionAdapter &&
            Bus->ComponentEntry.Identifier != NULL &&
            strcmp(Bus->ComponentEntry.Identifier, PI_FIRMWARE_BUS) == 0)
        {
            return Bus;
        }
    }

    return NULL;
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * ACPI describes the devices that no bus can enumerate. Without it the loader
 * looks for them and lists them under an ISA adapter of the hardware tree, and
 * each becomes an instance the root enumerator picks up. The loader lists none
 * on an ACPI machine, which retires the instances an earlier start recorded.
 */
CODE_SEG("INIT")
VOID
PiMapFirmwareDevices(
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    UNICODE_STRING RootName = RTL_CONSTANT_STRING(ENUM_ROOT L"\\ROOT");
    PCONFIGURATION_COMPONENT_DATA Bus, Component;
    UNICODE_STRING DeviceName;
    HANDLE RootKey, DeviceKey;
    ULONG Number, i;

    PAGED_CODE();

    if (LoaderBlock == NULL) return;

    Bus = PiFindFirmwareBus(LoaderBlock->ConfigurationRoot);

    if (!NT_SUCCESS(IopCreateDeviceKeyPath(&RootName, REG_OPTION_NON_VOLATILE, &RootKey))) return;

    for (i = 0; i < RTL_NUMBER_OF(PiFirmwareDevices); i++)
    {
        Component = Bus ? Bus->Child : NULL;
        while (Component != NULL && Component->ComponentEntry.Type != PiFirmwareDevices[i].Type)
            Component = Component->Sibling;

        RtlInitUnicodeString(&DeviceName, PiFirmwareDevices[i].DeviceId);
        if (Component == NULL)
        {
            if (!NT_SUCCESS(IopOpenRegistryKeyEx(&DeviceKey, RootKey, &DeviceName, KEY_READ))) continue;
        }
        else if (!NT_SUCCESS(IopCreateRegistryKeyEx(&DeviceKey, RootKey, &DeviceName, KEY_ALL_ACCESS,
                                                    REG_OPTION_NON_VOLATILE, NULL)))
        {
            continue;
        }

        PiForgetFirmwareInstances(DeviceKey);

        for (Number = 0; Component != NULL; Component = Component->Sibling)
        {
            if (Component->ComponentEntry.Type == PiFirmwareDevices[i].Type)
                PiRecordFirmwareDevice(DeviceKey, &Number, PiFirmwareDevices[i].DeviceId, Component);
        }

        ZwClose(DeviceKey);
    }

    ZwClose(RootKey);
}
