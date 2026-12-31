/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ACPI driver offers no other address for the serial port that the kernel debugger uses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/acpi/buspdo.c"
#include <hostrt.h>

static int SerialPort;
static BOOLEAN DebuggerPort;
static ULONG Programmed;
static ACPI_RESOURCE Current[2], Possible[6];

BOOLEAN acpi_bus_is_debugger_port(ACPI_HANDLE Handle)
{
    HOST_CHECK(Handle == &SerialPort);
    return DebuggerPort;
}

void acpi_bus_correct_debugger_port(ACPI_RESOURCE *Resource)
{
    if (Resource->Type == ACPI_RESOURCE_TYPE_IO && Resource->Data.Io.Minimum == 0xF8)
        Resource->Data.Io.Minimum = Resource->Data.Io.Maximum = 0x3F8;
}

ACPI_STATUS AcpiGetHandle(ACPI_HANDLE Parent, const char *Name, ACPI_HANDLE *Handle)
{
    HOST_CHECK(Parent == &SerialPort && !strcmp(Name, "_SRS"));
    *Handle = &SerialPort;
    return AE_OK;
}

ACPI_STATUS BuspSetCurrentResources(ACPI_HANDLE Handle, ACPI_BUFFER *Buffer)
{
    HOST_CHECK(Handle == &SerialPort);
    Programmed = ((ACPI_RESOURCE *)Buffer->Pointer)->Data.Io.Minimum;
    return AE_OK;
}

int acpi_bus_get_device(ACPI_HANDLE Handle, struct acpi_device **Device)
{
    (void)Handle;
    *Device = NULL;
    return -1;
}

static ACPI_STATUS Copy(ACPI_BUFFER *Buffer, const ACPI_RESOURCE *Resources, SIZE_T Size)
{
    if (Buffer->Length < Size)
    {
        Buffer->Length = Size;
        return AE_BUFFER_OVERFLOW;
    }
    memcpy(Buffer->Pointer, Resources, Size);
    return AE_OK;
}

ACPI_STATUS BuspGetCurrentResources(ACPI_HANDLE Handle, ACPI_BUFFER *Buffer)
{
    (void)Handle;
    return Copy(Buffer, Current, sizeof(Current));
}

ACPI_STATUS BuspGetPossibleResources(ACPI_HANDLE Handle, ACPI_BUFFER *Buffer)
{
    (void)Handle;
    return Copy(Buffer, Possible, sizeof(Possible));
}

static ACPI_RESOURCE Item(UINT32 Type, UINT16 Port)
{
    ACPI_RESOURCE Resource;

    memset(&Resource, 0, sizeof(Resource));
    Resource.Type = Type;
    Resource.Length = sizeof(Resource);
    if (Type == ACPI_RESOURCE_TYPE_IO)
    {
        Resource.Data.Io.IoDecode = ACPI_DECODE_16;
        Resource.Data.Io.Alignment = 1;
        Resource.Data.Io.AddressLength = 8;
        Resource.Data.Io.Minimum = Resource.Data.Io.Maximum = Port;
    }
    return Resource;
}

/* Returns whether the device may be given the port, and how many settings it has in all */
static BOOLEAN Offered(ULONG Port, PULONG Alternatives)
{
    PDO_DEVICE_DATA Device;
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements;
    PIO_RESOURCE_LIST List;
    BOOLEAN Found = FALSE;
    ULONG Index, Entry;
    IRP Irp;

    memset(&Device, 0, sizeof(Device));
    memset(&Irp, 0, sizeof(Irp));
    Device.AcpiHandle = &SerialPort;
    Device.HardwareIDs = L"ACPI\\PNP0501\0";
    HOST_CHECK(Bus_PDO_QueryResourceRequirements(&Device, &Irp) == STATUS_SUCCESS);
    Requirements = (PIO_RESOURCE_REQUIREMENTS_LIST)Irp.IoStatus.Information;
    HOST_CHECK(Requirements != NULL);
    *Alternatives = Requirements->AlternativeLists;
    List = Requirements->List;
    for (Index = 0; Index < Requirements->AlternativeLists; Index++)
    {
        for (Entry = 0; Entry < List->Count; Entry++)
        {
            if (List->Descriptors[Entry].Type == CmResourceTypePort &&
                List->Descriptors[Entry].u.Port.MinimumAddress.QuadPart == Port)
                Found = TRUE;
        }
        List = (PIO_RESOURCE_LIST)&List->Descriptors[List->Count];
    }
    return Found;
}

/* Returns the address the firmware was told to move the device to, or 0 */
static ULONG Assign(ULONG Port)
{
    PDO_DEVICE_DATA Device;
    CM_RESOURCE_LIST Assigned;

    memset(&Device, 0, sizeof(Device));
    memset(&Assigned, 0, sizeof(Assigned));
    Device.AcpiHandle = &SerialPort;
    Device.HardwareIDs = L"ACPI\\PNP0501\0";
    Assigned.Count = 1;
    Assigned.List[0].PartialResourceList.Count = 1;
    Assigned.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypePort;
    Assigned.List[0].PartialResourceList.PartialDescriptors[0].u.Port.Start.QuadPart = Port;
    Assigned.List[0].PartialResourceList.PartialDescriptors[0].u.Port.Length = 8;
    Programmed = 0;
    HOST_CHECK(BuspProgramAssignedResources(&Device, &Assigned) == STATUS_SUCCESS);
    return Programmed;
}

int main(void)
{
    ULONG Alternatives;

    Current[0] = Item(ACPI_RESOURCE_TYPE_IO, 0x3F8);
    Current[1] = Item(ACPI_RESOURCE_TYPE_END_TAG, 0);
    Possible[0] = Item(ACPI_RESOURCE_TYPE_START_DEPENDENT, 0);
    Possible[1] = Item(ACPI_RESOURCE_TYPE_IO, 0x3F8);
    Possible[2] = Item(ACPI_RESOURCE_TYPE_START_DEPENDENT, 0);
    Possible[3] = Item(ACPI_RESOURCE_TYPE_IO, 0x2E8);
    Possible[4] = Item(ACPI_RESOURCE_TYPE_END_DEPENDENT, 0);
    Possible[5] = Item(ACPI_RESOURCE_TYPE_END_TAG, 0);

    HOST_CHECK_MSG(Offered(0x2E8, &Alternatives) && Alternatives == 2, "a serial port lost its other settings");
    HOST_CHECK(Offered(0x3F8, &Alternatives));
    HOST_CHECK(Assign(0x2E8) == 0x2E8);

    DebuggerPort = TRUE;
    HOST_CHECK_MSG(Assign(0x2E8) == 0, "the debugger's port was moved");
    HOST_CHECK_MSG(!Offered(0x2E8, &Alternatives), "the debugger's port can be moved");
    HOST_CHECK_MSG(Offered(0x3F8, &Alternatives) && Alternatives == 1, "the debugger's port lost its address");

    /* Firmware that loses the high byte of the current address */
    Current[0] = Item(ACPI_RESOURCE_TYPE_IO, 0xF8);
    HOST_CHECK_MSG(Offered(0x3F8, &Alternatives) && Alternatives == 1, "the debugger's port has a truncated address");
    return HOST_CHECK_DONE();
}
