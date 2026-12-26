/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register windows of PC serial ports and of the wide-spaced UART of the Intel Quark X1000
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <ntddk.h>
#include <hostcheck.h>

static ULONG Window[8];
static PHYSICAL_ADDRESS Mapped;
static SIZE_T MappedLength, UnmappedLength;
static UCHAR Port[8];
static ULONGLONG DebuggerPhysical;
static PUCHAR DebuggerPort;

#undef READ_PORT_UCHAR
#undef WRITE_PORT_UCHAR
#undef READ_REGISTER_UCHAR
#undef WRITE_REGISTER_UCHAR
#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_ULONG
#define READ_PORT_UCHAR(p) (*(p))
#define WRITE_PORT_UCHAR(p, v) (*(p) = (v))
#define READ_REGISTER_UCHAR(p) (*(p))
#define WRITE_REGISTER_UCHAR(p, v) (*(p) = (v))
#define READ_REGISTER_ULONG(p) (*(p))
#define WRITE_REGISTER_ULONG(p, v) (*(p) = (v))
#undef MmMapIoSpaceEx
#undef MmUnmapIoSpace
#undef MmGetPhysicalAddress
#undef MmSystemRangeStart
#undef KdComPortInUse
#define MmMapIoSpaceEx TestMap
#define MmUnmapIoSpace TestUnmap
#define MmGetPhysicalAddress TestPhysical
#define MmSystemRangeStart ((PVOID)(ULONG_PTR)0x80000000)
#define KdComPortInUse DebuggerPort

static PVOID TestMap(PHYSICAL_ADDRESS Address, SIZE_T Length, ULONG Protect)
{
    HOST_CHECK(Protect == (PAGE_READWRITE | PAGE_NOCACHE));
    Mapped = Address;
    MappedLength = Length;
    return Window;
}

static VOID TestUnmap(PVOID Base, SIZE_T Length)
{
    HOST_CHECK(Base == Window);
    UnmappedLength = Length;
}

static PHYSICAL_ADDRESS TestPhysical(PVOID Address)
{
    PHYSICAL_ADDRESS Result;

    HOST_CHECK(Address == DebuggerPort);
    Result.QuadPart = DebuggerPhysical;
    return Result;
}

#include "drivers/serial/serial/uart.c"

static union
{
    CM_PARTIAL_RESOURCE_LIST List;
    UCHAR Bytes[sizeof(CM_PARTIAL_RESOURCE_LIST) + 4 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)];
} Resources;

static VOID Add(UCHAR Type, ULONGLONG Start, ULONG Length)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &Resources.List.PartialDescriptors[Resources.List.Count++];

    Item->Type = Type;
    if (Type == CmResourceTypeInterrupt)
    {
        Item->u.Interrupt.Level = Item->u.Interrupt.Vector = 5;
        Item->u.Interrupt.Affinity = 1;
        return;
    }
    Item->Flags = Type == CmResourceTypePort ? CM_RESOURCE_PORT_IO : CM_RESOURCE_MEMORY_READ_WRITE;
    Item->u.Generic.Start.QuadPart = Start;
    Item->u.Generic.Length = Length;
}

static NTSTATUS Prepare(PSERIAL_REGISTERS Registers, UCHAR Shift)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Interrupt;

    RtlZeroMemory(Registers, sizeof(*Registers));
    Registers->Shift = Shift;
    MappedLength = UnmappedLength = 0;
    return SerialPrepareRegisters(Registers, &Resources.List, &Resources.List, &Interrupt);
}

static VOID SetQuark(VOID)
{
    RtlZeroMemory(&Resources, sizeof(Resources));
    Add(CmResourceTypeMemory, 0x9000b000, 0x1000);
    Add(CmResourceTypeMemory, 0x9000a000, 0x1000);
    Add(CmResourceTypeInterrupt, 0, 0);
}

int main(void)
{
    SERIAL_REGISTERS Registers;

    SetQuark();
    HOST_CHECK(Prepare(&Registers, 2) == STATUS_SUCCESS);
    HOST_CHECK(Registers.Mapped && Mapped.QuadPart == 0x9000b000 && MappedLength == 0x20);
    SerialWriteRegister(&Registers, 3, 0x83);
    HOST_CHECK(Window[3] == 0x83);
    Window[5] = 0xffffff60;
    HOST_CHECK(SerialReadRegister(&Registers, 5) == 0x60);
    SerialReleaseRegisters(&Registers);
    HOST_CHECK(UnmappedLength == 0x20 && !Registers.Base && !Registers.Mapped);

    /* Only a device that is described as wide-spaced has a window longer than its registers */
    HOST_CHECK(Prepare(&Registers, 0) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!MappedLength);

    DebuggerPort = (PUCHAR)(ULONG_PTR)0xffd00000;
    DebuggerPhysical = 0x9000b000;
    HOST_CHECK_MSG(Prepare(&Registers, 2) == STATUS_INSUFFICIENT_RESOURCES && !MappedLength, "the UART of the debugger is started");
    DebuggerPhysical = 0x9000c000;
    HOST_CHECK(Prepare(&Registers, 2) == STATUS_SUCCESS);
    SerialReleaseRegisters(&Registers);
    DebuggerPort = NULL;

    RtlZeroMemory(&Resources, sizeof(Resources));
    Add(CmResourceTypeMemory, 0xcf680000, 8);
    Add(CmResourceTypeInterrupt, 0, 0);
    HOST_CHECK(Prepare(&Registers, 0) == STATUS_SUCCESS && MappedLength == 8);
    SerialWriteRegister(&Registers, 1, 0x0d);
    HOST_CHECK(((PUCHAR)Window)[1] == 0x0d);
    SerialReleaseRegisters(&Registers);
    HOST_CHECK(UnmappedLength == 8);
    HOST_CHECK(Prepare(&Registers, 2) == STATUS_INSUFFICIENT_RESOURCES);

    RtlZeroMemory(&Resources, sizeof(Resources));
    Add(CmResourceTypePort, (ULONG_PTR)Port, 8);
    Add(CmResourceTypeInterrupt, 0, 0);
    HOST_CHECK(Prepare(&Registers, 0) == STATUS_SUCCESS && !Registers.Mapped && Registers.Base == Port);
    SerialWriteRegister(&Registers, 7, 0x5a);
    HOST_CHECK(Port[7] == 0x5a);
    SerialReleaseRegisters(&Registers);
    HOST_CHECK(!UnmappedLength);

    RtlZeroMemory(&Resources, sizeof(Resources));
    Add(CmResourceTypePort, 0x3f8, 8);
    Add(CmResourceTypeInterrupt, 0, 0);
    DebuggerPort = (PUCHAR)(ULONG_PTR)0x3f8;
    HOST_CHECK(Prepare(&Registers, 0) == STATUS_INSUFFICIENT_RESOURCES);
    DebuggerPort = (PUCHAR)(ULONG_PTR)0x2f8;
    HOST_CHECK(Prepare(&Registers, 0) == STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
