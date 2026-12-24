/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PC/AT devices reported to a system that has no ACPI to describe them
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include "../winload/winload.h"
#include <bios.h>
#include <cportlib/cportlib.h>
#include <drivers/pci/pci.h>

#define BIOS_BDA_SERIAL_PORTS       0x400
#define BIOS_BDA_PARALLEL_PORTS     0x408
#define BIOS_SERIAL_PORTS           4
#define BIOS_PARALLEL_PORTS         3

#define BIOS_PCI_PRESENT            0xB101
#define BIOS_PCI_SIGNATURE          0x20494350

#define I8042_DATA                  0x60
#define I8042_STATUS                0x64
#define I8042_OUTPUT_FULL           0x01
#define I8042_INPUT_FULL            0x02
#define I8042_AUX_DATA              0x20
#define I8042_ABSENT                0xFF
#define I8042_ENABLE_AUX            0xA8
#define I8042_WRITE_AUX             0xD4
#define I8042_IDENTIFY              0xF2
#define I8042_ACKNOWLEDGE           0xFA
#define I8042_WAIT_MILLISECONDS     250
#define I8042_DRAIN_BYTES           32

#define CMOS_INDEX                  0x70
#define CMOS_DATA                   0x71
#define CMOS_FLOPPY_TYPES           0x10

static
VOID
BiosSetPort(
    _Out_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor,
    _In_ ULONG Base,
    _In_ ULONG Length)
{
    Descriptor->Type = CmResourceTypePort;
    Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
    Descriptor->Flags = CM_RESOURCE_PORT_IO;
    Descriptor->u.Port.Start.QuadPart = Base;
    Descriptor->u.Port.Length = Length;
}

static
VOID
BiosSetInterrupt(
    _Out_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor,
    _In_ ULONG Irq)
{
    Descriptor->Type = CmResourceTypeInterrupt;
    Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
    Descriptor->Flags = CM_RESOURCE_INTERRUPT_LATCHED;
    Descriptor->u.Interrupt.Level = Irq;
    Descriptor->u.Interrupt.Vector = Irq;
    Descriptor->u.Interrupt.Affinity = (KAFFINITY)-1;
}

static
PCM_PARTIAL_RESOURCE_LIST
BiosAllocateResources(
    _In_ ULONG Descriptors,
    _In_ ULONG ExtraSize,
    _Out_ PULONG Size)
{
    PCM_PARTIAL_RESOURCE_LIST List = OslAllocateResourceList(Descriptors, ExtraSize, Size);

    if (List)
    {
        List->Version = 1;
        List->Revision = 1;
    }

    return List;
}

static
VOID
BiosAddPciBus(
    _In_ PCONFIGURATION_COMPONENT_DATA System)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PCM_PARTIAL_RESOURCE_LIST List;
    BIOS_REGISTERS Registers;
    PPCI_REGISTRY_INFO Info;
    ULONG Size;

    RtlZeroMemory(&Registers, sizeof(Registers));
    Registers.Eax = BIOS_PCI_PRESENT;
    BiosCall(0x1A, &Registers);

    if ((Registers.Eflags & BIOS_CARRY_FLAG) ||
        Registers.Edx != BIOS_PCI_SIGNATURE ||
        (Registers.Eax & 0xFF00) != 0)
    {
        return;
    }

    List = BiosAllocateResources(1, sizeof(*Info), &Size);
    if (!List)
        return;

    Descriptor = &List->PartialDescriptors[0];
    Descriptor->Type = CmResourceTypeDeviceSpecific;
    Descriptor->ShareDisposition = CmResourceShareUndetermined;
    Descriptor->u.DeviceSpecificData.DataSize = sizeof(*Info);

    Info = (PPCI_REGISTRY_INFO)(Descriptor + 1);
    Info->MajorRevision = (UCHAR)(Registers.Ebx >> 8);
    Info->MinorRevision = (UCHAR)Registers.Ebx;
    Info->NoBuses = (UCHAR)min((Registers.Ecx & 0xFF) + 1, 0xFF);
    Info->HardwareMechanism = (UCHAR)Registers.Eax;

    OslTrace("OS loader: PCI BIOS %x.%02x, %u buses, mechanism 0x%02x",
             Info->MajorRevision, Info->MinorRevision, Info->NoBuses, Info->HardwareMechanism);
    OslCreateComponent(System, AdapterClass, MultiFunctionAdapter, 0, "PCI", List, Size);
}

static
VOID
BiosAddSerialPorts(
    _In_ PCONFIGURATION_COMPONENT_DATA Bus)
{
    volatile USHORT* Ports = (volatile USHORT*)BIOS_BDA_SERIAL_PORTS;
    PCM_PARTIAL_RESOURCE_LIST List;
    CHAR Name[] = "COM1";
    ULONG Port, Irq, Size, i;

    for (i = 0; i < BIOS_SERIAL_PORTS; i++)
    {
        Port = Ports[i];
        if (Port == 0 || !CpDoesPortExist(UlongToPtr(Port)))
            continue;

        /* The BIOS closes the gaps in its table, so the address tells the interrupt, not the position */
        switch (Port)
        {
            case 0x3F8:
            case 0x3E8:
                Irq = 4;
                break;

            case 0x2F8:
            case 0x2E8:
                Irq = 3;
                break;

            default:
                Irq = (i & 1) ? 3 : 4;
                break;
        }

        List = BiosAllocateResources(2, 0, &Size);
        if (!List)
            return;

        BiosSetPort(&List->PartialDescriptors[0], Port, 8);
        BiosSetInterrupt(&List->PartialDescriptors[1], Irq);

        Name[3] = (CHAR)('1' + i);
        OslCreateComponent(Bus, ControllerClass, SerialController,
                           Input | Output | ConsoleIn | ConsoleOut, Name, List, Size);
    }
}

static
VOID
BiosAddParallelPorts(
    _In_ PCONFIGURATION_COMPONENT_DATA Bus)
{
    volatile USHORT* Ports = (volatile USHORT*)BIOS_BDA_PARALLEL_PORTS;
    PCM_PARTIAL_RESOURCE_LIST List;
    CHAR Name[] = "PARALLEL1";
    ULONG Size, i;

    for (i = 0; i < BIOS_PARALLEL_PORTS; i++)
    {
        if (Ports[i] == 0)
            continue;

        /* The port driver polls, so the interrupt stays free for the PCI devices the BIOS may have put on it */
        List = BiosAllocateResources(1, 0, &Size);
        if (!List)
            return;

        BiosSetPort(&List->PartialDescriptors[0], Ports[i], 3);

        Name[8] = (CHAR)('1' + i);
        OslCreateComponent(Bus, ControllerClass, ParallelController, Output, Name, List, Size);
    }
}

static
BOOLEAN
BiosWriteI8042(
    _In_ USHORT Port,
    _In_ UCHAR Value)
{
    ULONG i;

    for (i = 0; i < I8042_WAIT_MILLISECONDS; i++)
    {
        if (!(__inbyte(I8042_STATUS) & I8042_INPUT_FULL))
        {
            __outbyte(Port, Value);
            return TRUE;
        }

        StallExecutionProcessor(1000);
    }

    return FALSE;
}

static
BOOLEAN
BiosReadAux(
    _Out_ PUCHAR Value)
{
    UCHAR Status;
    ULONG i;

    for (i = 0; i < I8042_WAIT_MILLISECONDS; i++)
    {
        Status = __inbyte(I8042_STATUS);
        if (Status & I8042_OUTPUT_FULL)
        {
            *Value = __inbyte(I8042_DATA);
            if (Status & I8042_AUX_DATA)
                return TRUE;
        }

        StallExecutionProcessor(1000);
    }

    return FALSE;
}

static
VOID
BiosDrainI8042(VOID)
{
    ULONG i;

    for (i = 0; i < I8042_DRAIN_BYTES && (__inbyte(I8042_STATUS) & I8042_OUTPUT_FULL); i++)
    {
        __inbyte(I8042_DATA);
        StallExecutionProcessor(1000);
    }
}

static
BOOLEAN
BiosHasPs2Mouse(VOID)
{
    UCHAR Answer = 0, Identifier;
    BOOLEAN Present;

    BiosDrainI8042();

    Present = BiosWriteI8042(I8042_STATUS, I8042_ENABLE_AUX) &&
              BiosWriteI8042(I8042_STATUS, I8042_WRITE_AUX) &&
              BiosWriteI8042(I8042_DATA, I8042_IDENTIFY) &&
              BiosReadAux(&Answer) &&
              Answer == I8042_ACKNOWLEDGE &&
              BiosReadAux(&Identifier);

    BiosDrainI8042();
    return Present;
}

static
VOID
BiosAddInputDevices(
    _In_ PCONFIGURATION_COMPONENT_DATA Bus)
{
    PCM_PARTIAL_RESOURCE_LIST List;
    ULONG Size;

    if (__inbyte(I8042_STATUS) == I8042_ABSENT)
        return;

    List = BiosAllocateResources(3, 0, &Size);
    if (!List)
        return;

    BiosSetPort(&List->PartialDescriptors[0], I8042_DATA, 1);
    BiosSetPort(&List->PartialDescriptors[1], I8042_STATUS, 1);
    BiosSetInterrupt(&List->PartialDescriptors[2], 1);
    OslCreateComponent(Bus, ControllerClass, KeyboardController, Input | ConsoleIn, "8042", List, Size);

    if (!BiosHasPs2Mouse())
        return;

    List = BiosAllocateResources(1, 0, &Size);
    if (!List)
        return;

    BiosSetInterrupt(&List->PartialDescriptors[0], 12);
    OslCreateComponent(Bus, ControllerClass, PointerController, Input, "8042", List, Size);
}

static
VOID
BiosAddFloppyController(
    _In_ PCONFIGURATION_COMPONENT_DATA Bus)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PCM_PARTIAL_RESOURCE_LIST List;
    ULONG Size;
    UCHAR Types;

    __outbyte(CMOS_INDEX, CMOS_FLOPPY_TYPES);
    Types = __inbyte(CMOS_DATA);
    if (Types == 0 || Types == 0xFF)
        return;

    List = BiosAllocateResources(4, 0, &Size);
    if (!List)
        return;

    /* 3F6 belongs to the first IDE channel */
    BiosSetPort(&List->PartialDescriptors[0], 0x3F0, 6);
    BiosSetPort(&List->PartialDescriptors[1], 0x3F7, 1);
    BiosSetInterrupt(&List->PartialDescriptors[2], 6);

    Descriptor = &List->PartialDescriptors[3];
    Descriptor->Type = CmResourceTypeDma;
    Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
    Descriptor->Flags = CM_RESOURCE_DMA_8;
    Descriptor->u.Dma.Channel = 2;

    /* No drives below it: the floppy driver reads their types from the CMOS */
    OslCreateComponent(Bus, ControllerClass, DiskController, Input | Output, "FLOPPY", List, Size);
}

VOID
FwAddLegacyDevices(
    _In_ PCONFIGURATION_COMPONENT_DATA System)
{
    PCONFIGURATION_COMPONENT_DATA Bus;
    PCM_PARTIAL_RESOURCE_LIST List;
    ULONG Size;

    BiosAddPciBus(System);

    List = BiosAllocateResources(0, 0, &Size);
    if (!List)
        return;

    Bus = OslCreateComponent(System, AdapterClass, MultiFunctionAdapter, 0, "ISA", List, Size);
    if (!Bus)
        return;

    BiosAddSerialPorts(Bus);
    BiosAddParallelPorts(Bus);
    BiosAddInputDevices(Bus);
    BiosAddFloppyController(Bus);
}
