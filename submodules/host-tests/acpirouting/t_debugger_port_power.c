/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ACPI driver keeps the power of the serial port that the kernel debugger uses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostcheck.h>

static PUCHAR DebuggerPort;
static ULONGLONG DebuggerPhysical;

static PHYSICAL_ADDRESS TestPhysical(PVOID Address)
{
    PHYSICAL_ADDRESS Result;

    HOST_CHECK(Address == DebuggerPort);
    Result.QuadPart = DebuggerPhysical;
    return Result;
}

#undef MmGetPhysicalAddress
#undef MmSystemRangeStart
#undef KdComPortInUse
#define MmGetPhysicalAddress TestPhysical
#define MmSystemRangeStart ((PVOID)(ULONG_PTR)0x80000000)
#define KdComPortInUse DebuggerPort

#include "drivers/bus/acpi/busmgr/bus.c"

#define MAPPED_PORT ((PUCHAR)(ULONG_PTR)0xFFC01000)

static struct acpi_device Device;
static ACPI_RESOURCE Resources[2], Possible;
static char Method[8];

ACPI_STATUS AcpiGetData(ACPI_HANDLE Handle, ACPI_OBJECT_HANDLER Handler, void **Data)
{
    (void)Handler;
    HOST_CHECK(Handle == &Device);
    *Data = &Device;
    return AE_OK;
}

ACPI_STATUS AcpiEvaluateObject(ACPI_HANDLE Handle, ACPI_STRING Name, ACPI_OBJECT_LIST *Arguments, ACPI_BUFFER *Result)
{
    (void)Arguments; (void)Result;
    HOST_CHECK(Handle == &Device);
    snprintf(Method, sizeof(Method), "%s", Name);
    return AE_OK;
}

ACPI_STATUS BuspWalkResources(ACPI_HANDLE Handle, char *Name, ACPI_WALK_RESOURCE_CALLBACK Callback, void *Context)
{
    ULONG Index;

    HOST_CHECK(Handle == &Device);
    if (!strcmp(Name, "_PRS"))
    {
        if (!Possible.Type)
            return AE_NOT_FOUND;
        Callback(&Possible, Context);
        return AE_OK;
    }
    HOST_CHECK(!strcmp(Name, "_CRS"));
    for (Index = 0; Index < RTL_NUMBER_OF(Resources); Index++)
    {
        ACPI_STATUS Status = Callback(&Resources[Index], Context);

        if (Status == AE_CTRL_TERMINATE)
            break;
        if (ACPI_FAILURE(Status))
            return Status;
    }
    return AE_OK;
}

ACPI_STATUS AcpiResourceToAddress64(ACPI_RESOURCE *Resource, ACPI_RESOURCE_ADDRESS64 *Out)
{
    if (Resource->Type != ACPI_RESOURCE_TYPE_ADDRESS64)
        return AE_BAD_PARAMETER;
    *Out = Resource->Data.Address64;
    return AE_OK;
}

static void Io(UINT16 Start, UINT8 Length)
{
    memset(Resources, 0, sizeof(Resources));
    Resources[0].Type = ACPI_RESOURCE_TYPE_IRQ;
    Resources[1].Type = ACPI_RESOURCE_TYPE_IO;
    Resources[1].Data.Io.Minimum = Resources[1].Data.Io.Maximum = Start;
    Resources[1].Data.Io.AddressLength = Length;
}

/* Returns the method that a change from one power state to another ran, or an empty string */
static const char *Change(int From, int To)
{
    int State;

    memset(&Device, 0, sizeof(Device));
    Device.handle = &Device;
    KeInitializeMutex(&Device.power_lock, 0);
    Device.flags.power_manageable = 1;
    Device.power.state = From;
    for (State = ACPI_STATE_D0; State <= ACPI_STATE_D3_HOT; State++)
    {
        Device.power.states[State].flags.valid = 1;
        Device.power.states[State].flags.explicit_set = 1;
    }
    Method[0] = 0;
    HOST_CHECK(acpi_bus_set_power(&Device, To) == 0);
    HOST_CHECK(Device.power.state == (Method[0] ? To : From));
    return Method;
}

int main(void)
{
    /* No debugger: a serial port is turned off as any device is */
    Io(0x3F8, 8);
    HOST_CHECK(!strcmp(Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT), "_PS3"));

    /* The debugger's port stays on, whichever low-power state is asked for */
    DebuggerPort = (PUCHAR)(ULONG_PTR)0x3F8;
    HOST_CHECK_MSG(!Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT)[0], "the debugger's port was turned off");
    HOST_CHECK_MSG(!Change(ACPI_STATE_D0, ACPI_STATE_D1)[0], "the debugger's port was put in D1");
    HOST_CHECK_MSG(!strcmp(Change(ACPI_STATE_D3_HOT, ACPI_STATE_D0), "_PS0"), "the debugger's port was not turned on");

    /* The other serial port is not the debugger's */
    Io(0x2F8, 8);
    HOST_CHECK(!strcmp(Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT), "_PS3"));

    /* Some firmware loses the high byte of the current address. The settings it offers tell whose port it can be */
    Io(0xF8, 8);
    HOST_CHECK(!strcmp(Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT), "_PS3"));
    Possible = Resources[1];
    Possible.Data.Io.Minimum = Possible.Data.Io.Maximum = 0x3F8;
    HOST_CHECK_MSG(!Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT)[0], "the debugger's port with a truncated address was turned off");
    acpi_bus_correct_debugger_port(&Resources[1]);
    HOST_CHECK_MSG(Resources[1].Data.Io.Minimum == 0x3F8 && Resources[1].Data.Io.Maximum == 0x3F8,
                   "the truncated address became 0x%x", Resources[1].Data.Io.Minimum);
    Possible.Data.Io.Minimum = Possible.Data.Io.Maximum = 0x2F8;
    Io(0xF8, 8);
    HOST_CHECK(!strcmp(Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT), "_PS3"));

    /* A complete address is not the debugger's port because the device could be moved there, and is not corrected */
    Possible.Data.Io.Minimum = Possible.Data.Io.Maximum = 0x3F8;
    Io(0x2F8, 8);
    HOST_CHECK(!strcmp(Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT), "_PS3"));
    acpi_bus_correct_debugger_port(&Resources[1]);
    HOST_CHECK(Resources[1].Data.Io.Minimum == 0x2F8);
    Io(0x60, 1);
    acpi_bus_correct_debugger_port(&Resources[1]);
    HOST_CHECK(Resources[1].Data.Io.Minimum == 0x60);
    memset(&Possible, 0, sizeof(Possible));

    Resources[1].Type = ACPI_RESOURCE_TYPE_FIXED_IO;
    Resources[1].Data.FixedIo.Address = 0x3F8;
    Resources[1].Data.FixedIo.AddressLength = 8;
    HOST_CHECK_MSG(!Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT)[0], "a debugger port at a fixed address was turned off");

    /* Memory at the number of an I/O port is not that port */
    memset(&Resources[1], 0, sizeof(Resources[1]));
    Resources[1].Type = ACPI_RESOURCE_TYPE_FIXED_MEMORY32;
    Resources[1].Data.FixedMemory32.Address = 0x3F8;
    Resources[1].Data.FixedMemory32.AddressLength = 0x1000;
    HOST_CHECK(!strcmp(Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT), "_PS3"));

    /* A mapped port is known by its physical address */
    DebuggerPort = MAPPED_PORT;
    DebuggerPhysical = 0x9000B000;
    Resources[1].Data.FixedMemory32.Address = 0x9000B000;
    HOST_CHECK_MSG(!Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT)[0], "the debugger's mapped port was turned off");
    Resources[1].Data.FixedMemory32.Address = 0x9000C000;
    HOST_CHECK(!strcmp(Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT), "_PS3"));

    memset(&Resources[1], 0, sizeof(Resources[1]));
    Resources[1].Type = ACPI_RESOURCE_TYPE_ADDRESS64;
    Resources[1].Data.Address64.ResourceType = ACPI_MEMORY_RANGE;
    Resources[1].Data.Address64.Address.Minimum = 0x9000B000;
    Resources[1].Data.Address64.Address.AddressLength = 0x1000;
    HOST_CHECK_MSG(!Change(ACPI_STATE_D0, ACPI_STATE_D3_HOT)[0], "the debugger's port in an address space range was turned off");
    return HOST_CHECK_DONE();
}
