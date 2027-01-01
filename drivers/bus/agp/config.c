/*
 * PROJECT:     LiberNT AGP bus filter driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to the configuration space of both ends of the port
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp.h"

#define AGP_CLEAR_POLLS     1000

ULONG
AgpReadTarget(
    _In_ PAGP_DEVICE Device,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    ULONG Value = 0;

    ASSERT(Length == 1 || Length == 2 || Length == 4);
    if (Device->Target.GetBusData(Device->Target.Context, PCI_WHICHSPACE_CONFIG, &Value, Offset, Length) != Length)
        return 0;
    return Value;
}

VOID
AgpWriteTarget(
    _In_ PAGP_DEVICE Device,
    _In_ ULONG Offset,
    _In_ ULONG Length,
    _In_ ULONG Value)
{
    ASSERT(Length == 1 || Length == 2 || Length == 4);
    Device->Target.SetBusData(Device->Target.Context, PCI_WHICHSPACE_CONFIG, &Value, Offset, Length);
}

ULONG
AgpReadConfig(
    _In_ ULONG Bus,
    _In_ ULONG Slot,
    _In_ ULONG Offset)
{
    ULONG Value = MAXULONG;

    ASSERT((Offset & 3) == 0);
    if (HalGetBusDataByOffset(PCIConfiguration, Bus, Slot, &Value, Offset, sizeof(Value)) != sizeof(Value))
        return MAXULONG;
    return Value;
}

VOID
AgpWriteConfig(
    _In_ ULONG Bus,
    _In_ ULONG Slot,
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    ASSERT((Offset & 3) == 0);
    HalSetBusDataByOffset(PCIConfiguration, Bus, Slot, &Value, Offset, sizeof(Value));
}

UCHAR
AgpFindMasterCapability(
    _In_ ULONG Bus,
    _In_ ULONG Slot)
{
    ULONG Offset, Header, i;

    if (AgpReadConfig(Bus, Slot, 0) == MAXULONG ||
        !(AgpReadConfig(Bus, Slot, FIELD_OFFSET(PCI_COMMON_CONFIG, Command)) & ((ULONG)PCI_STATUS_CAPABILITIES_LIST << 16)))
    {
        return 0;
    }

    Offset = AgpReadConfig(Bus, Slot, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CapabilitiesPtr)) & 0xFC;
    for (i = 0; Offset >= PCI_COMMON_HDR_LENGTH && i < AGP_MAX_CAPABILITIES; i++)
    {
        Header = AgpReadConfig(Bus, Slot, Offset);
        if ((UCHAR)Header == PCI_CAPABILITY_ID_AGP)
            return (UCHAR)Offset;
        Offset = (Header >> 8) & 0xFC;
    }

    return 0;
}

NTSTATUS
AgpWaitForClear(
    _In_ ULONG (*Read)(_In_ PAGP_DEVICE Device, _In_ ULONG Index),
    _In_ PAGP_DEVICE Device,
    _In_ ULONG Index)
{
    ULONG i;

    for (i = 0; i < AGP_CLEAR_POLLS; i++)
    {
        if (Read(Device, Index) == 0)
            return STATUS_SUCCESS;
        KeStallExecutionProcessor(1);
    }

    return STATUS_IO_TIMEOUT;
}
