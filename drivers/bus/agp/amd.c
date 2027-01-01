/*
 * PROJECT:     LiberNT AGP bus filter driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AMD chipsets and processors with a table of their own
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp.h"

#define AMD_REGISTERS           0x14
#define AMD_APCTRL              0xAC
#define AMD_MODECTRL            0xB0
#define AMD_MODECTRL2           0xB2

#define APCTRL_VALID            0x01
#define APCTRL_SIZE             0x0E
#define MODECTRL_SYNC           0x80
#define MODECTRL2_CACHE_DIRECTORY 0x02

#define AMD_STATUS              0x02
#define AMD_ATTBASE             0x04
#define AMD_TLBCTRL             0x0C
#define STATUS_TLB_ENABLE       0x0004

#define NORTH_FIRST_DEVICE      24
#define NORTH_DEVICE_COUNT      8
#define NORTH_FUNCTION          3
#define NORTH_MISC_K8           0x11031022
#define NORTH_MISC_10H          0x12031022
#define NORTH_APCTRL            0x90
#define NORTH_APBASE            0x94
#define NORTH_ATTBASE           0x98
#define NORTH_CACHECTRL         0x9C

#define NORTH_APCTRL_ENABLE     0x00000001
#define NORTH_APCTRL_SIZE       0x0000000E
#define NORTH_APCTRL_DISABLED   0x00000030
#define NORTH_APBASE_MASK       0x00007FFF
#define NORTH_CACHECTRL_FLUSH   0x00000001

static
NTSTATUS
AmdQueryAperture(
    _Inout_ PAGP_DEVICE Device)
{
    PHYSICAL_ADDRESS Registers;

    if (Device->Registers == NULL)
    {
        Registers.QuadPart = AgpReadTarget(Device, AMD_REGISTERS, sizeof(ULONG)) & PCI_ADDRESS_MEMORY_ADDRESS_MASK;
        if (Registers.QuadPart == 0)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Device->Registers = MmMapIoSpace(Registers, PAGE_SIZE, MmNonCached);
        if (Device->Registers == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    Device->ApertureBase.QuadPart = AgpReadTarget(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[0]), sizeof(ULONG)) &
                                    PCI_ADDRESS_MEMORY_ADDRESS_MASK;
    Device->AperturePages = 1UL << (((AgpReadTarget(Device, AMD_APCTRL, sizeof(UCHAR)) & APCTRL_SIZE) >> 1) + 25 - PAGE_SHIFT);
    return STATUS_SUCCESS;
}

static
ULONG
AmdReadTlbControl(
    _In_ PAGP_DEVICE Device,
    _In_ ULONG Index)
{
    UNREFERENCED_PARAMETER(Index);
    return READ_REGISTER_ULONG((PULONG)(Device->Registers + AMD_TLBCTRL));
}

static
NTSTATUS
AmdFlushTlb(
    _In_ PAGP_DEVICE Device)
{
    WRITE_REGISTER_ULONG((PULONG)(Device->Registers + AMD_TLBCTRL), 1);
    return AgpWaitForClear(AmdReadTlbControl, Device, 0);
}

static
NTSTATUS
AmdEnable(
    _In_ PAGP_DEVICE Device)
{
    PUSHORT Status = (PUSHORT)(Device->Registers + AMD_STATUS);

    WRITE_REGISTER_ULONG((PULONG)(Device->Registers + AMD_ATTBASE), Device->DirectoryPhysical.LowPart);
    AgpWriteTarget(Device, AMD_MODECTRL, sizeof(UCHAR), MODECTRL_SYNC);
    AgpWriteTarget(Device, AMD_MODECTRL2, sizeof(UCHAR), MODECTRL2_CACHE_DIRECTORY);
    WRITE_REGISTER_USHORT(Status, READ_REGISTER_USHORT(Status) | STATUS_TLB_ENABLE);
    AgpWriteTarget(Device, AMD_APCTRL, sizeof(UCHAR), AgpReadTarget(Device, AMD_APCTRL, sizeof(UCHAR)) | APCTRL_VALID);
    return AmdFlushTlb(Device);
}

static
VOID
AmdDisable(
    _In_ PAGP_DEVICE Device)
{
    PUSHORT Status = (PUSHORT)(Device->Registers + AMD_STATUS);

    WRITE_REGISTER_USHORT(Status, READ_REGISTER_USHORT(Status) & ~STATUS_TLB_ENABLE);
    AgpWriteTarget(Device, AMD_MODECTRL, sizeof(UCHAR), 0);
    WRITE_REGISTER_ULONG((PULONG)(Device->Registers + AMD_ATTBASE), 0);
}

const AGP_BACKEND AgpAmdBackend =
{
    AmdQueryAperture,
    AmdEnable,
    AmdDisable,
    AmdFlushTlb,
    0x01,
    TRUE
};

static
ULONG
NorthSlot(
    _In_ ULONG Index)
{
    PCI_SLOT_NUMBER Slot;

    ASSERT(Index < NORTH_DEVICE_COUNT);
    Slot.u.AsULONG = 0;
    Slot.u.bits.DeviceNumber = NORTH_FIRST_DEVICE + Index;
    Slot.u.bits.FunctionNumber = NORTH_FUNCTION;
    return Slot.u.AsULONG;
}

static
NTSTATUS
Amd64QueryAperture(
    _Inout_ PAGP_DEVICE Device)
{
    ULONG Base = AgpReadTarget(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[0]), sizeof(ULONG)) &
                 PCI_ADDRESS_MEMORY_ADDRESS_MASK;
    ULONG Order = 0;
    ULONG i;

    Device->NorthBridges = 0;
    for (i = 0; i < NORTH_DEVICE_COUNT; i++)
    {
        ULONG Id = AgpReadConfig(0, NorthSlot(i), 0);
        ULONG Size;

        if (Id != NORTH_MISC_K8 && Id != NORTH_MISC_10H)
            continue;

        Size = (AgpReadConfig(0, NorthSlot(i), NORTH_APCTRL) & NORTH_APCTRL_SIZE) >> 1;
        if ((ULONG64)(AgpReadConfig(0, NorthSlot(i), NORTH_APBASE) & NORTH_APBASE_MASK) << 25 != Base ||
            Size > 6 ||
            (Device->NorthBridges != 0 && Size != Order))
        {
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        }

        Order = Size;
        Device->NorthBridges |= 1UL << i;
    }

    if (Device->NorthBridges == 0)
        return STATUS_NO_SUCH_DEVICE;

    Device->ApertureBase.QuadPart = Base;
    Device->AperturePages = 1UL << (Order + 25 - PAGE_SHIFT);
    return STATUS_SUCCESS;
}

static
ULONG
Amd64ReadFlush(
    _In_ PAGP_DEVICE Device,
    _In_ ULONG Index)
{
    UNREFERENCED_PARAMETER(Device);
    return AgpReadConfig(0, NorthSlot(Index), NORTH_CACHECTRL) & NORTH_CACHECTRL_FLUSH;
}

static
NTSTATUS
Amd64FlushTlb(
    _In_ PAGP_DEVICE Device)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;

    for (i = 0; i < NORTH_DEVICE_COUNT; i++)
    {
        if (Device->NorthBridges & (1UL << i))
            AgpWriteConfig(0, NorthSlot(i), NORTH_CACHECTRL, AgpReadConfig(0, NorthSlot(i), NORTH_CACHECTRL) | NORTH_CACHECTRL_FLUSH);
    }
    for (i = 0; i < NORTH_DEVICE_COUNT && NT_SUCCESS(Status); i++)
    {
        if (Device->NorthBridges & (1UL << i))
            Status = AgpWaitForClear(Amd64ReadFlush, Device, i);
    }

    return Status;
}

static
NTSTATUS
Amd64Enable(
    _In_ PAGP_DEVICE Device)
{
    ULONG i;

    for (i = 0; i < NORTH_DEVICE_COUNT; i++)
    {
        if (!(Device->NorthBridges & (1UL << i)))
            continue;
        AgpWriteConfig(0, NorthSlot(i), NORTH_ATTBASE, (ULONG)(Device->TablePhysical.QuadPart >> 8));
        AgpWriteConfig(0,
                       NorthSlot(i),
                       NORTH_APCTRL,
                       (AgpReadConfig(0, NorthSlot(i), NORTH_APCTRL) & ~NORTH_APCTRL_DISABLED) | NORTH_APCTRL_ENABLE);
    }

    return Amd64FlushTlb(Device);
}

static
VOID
Amd64Disable(
    _In_ PAGP_DEVICE Device)
{
    ULONG i;

    for (i = 0; i < NORTH_DEVICE_COUNT; i++)
    {
        if (Device->NorthBridges & (1UL << i))
            AgpWriteConfig(0, NorthSlot(i), NORTH_APCTRL, AgpReadConfig(0, NorthSlot(i), NORTH_APCTRL) & ~NORTH_APCTRL_ENABLE);
    }
}

const AGP_BACKEND AgpAmd64Backend =
{
    Amd64QueryAperture,
    Amd64Enable,
    Amd64Disable,
    Amd64FlushTlb,
    0x03,
    FALSE
};
