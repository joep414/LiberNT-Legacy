/*
 * PROJECT:     LiberNT AGP bus filter driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transfer rate shared by the chipset and the display adapter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp.h"

#define NDEBUG
#include <debug.h>

#define MODE_QUEUE_MASK         0xFF000000UL
#define MODE_REQUEST_SIZE_MASK  0x0000E000UL
#define MODE_CALIBRATION_MASK   0x00001C00UL
#define MODE_SIDEBAND           0x00000200UL
#define MODE_ENABLE             0x00000100UL
#define MODE_FAST_WRITE         0x00000010UL
#define MODE_AGP3               0x00000008UL
#define MODE_RATE_MASK          0x00000007UL
#define MODE_RATE3_MASK         0x00000003UL

BOOLEAN
AgpSelectCommand(
    _In_ ULONG TargetStatus,
    _In_ ULONG MasterStatus,
    _In_ ULONG RateFlags,
    _Out_ PULONG Command)
{
    ULONG Common = TargetStatus & MasterStatus;
    ULONG Allowed = RateFlags & 0xF;
    ULONG Rate;

    *Command = 0;
    if ((TargetStatus ^ MasterStatus) & MODE_AGP3)
        return FALSE;

    if (Allowed == 0)
        Allowed = 0xF;
    if (Common & MODE_AGP3)
        Rate = Common & MODE_RATE3_MASK & (Allowed >> 2);
    else
        Rate = Common & MODE_RATE_MASK & Allowed;
    if (Rate == 0)
        return FALSE;

    while (Rate & (Rate - 1))
        Rate &= Rate - 1;

    *Command = MODE_ENABLE | Rate | min(TargetStatus & MODE_QUEUE_MASK, MasterStatus & MODE_QUEUE_MASK);
    if (!(RateFlags & AGP_SET_RATE_DISABLE_FW))
        *Command |= Common & MODE_FAST_WRITE;
    if (Common & MODE_AGP3)
    {
        *Command |= MODE_SIDEBAND |
                    max(TargetStatus & MODE_REQUEST_SIZE_MASK, MasterStatus & MODE_REQUEST_SIZE_MASK) |
                    min(TargetStatus & MODE_CALIBRATION_MASK, MasterStatus & MODE_CALIBRATION_MASK);
    }
    else if (!(RateFlags & AGP_SET_RATE_DISABLE_SBA))
    {
        *Command |= Common & MODE_SIDEBAND;
    }

    return TRUE;
}

static
BOOLEAN
AgpFindMaster(
    _Inout_ PAGP_DEVICE Device)
{
    PCI_SLOT_NUMBER Slot;
    UCHAR Bus = 0;
    ULONG DeviceNumber, FunctionNumber;

    if (Device->Bridge.GetBusData(Device->Bridge.Context,
                                  PCI_WHICHSPACE_CONFIG,
                                  &Bus,
                                  FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.SecondaryBus),
                                  sizeof(Bus)) != sizeof(Bus) ||
        Bus == 0)
    {
        return FALSE;
    }

    Slot.u.AsULONG = 0;
    for (DeviceNumber = 0; DeviceNumber < PCI_MAX_DEVICES; DeviceNumber++)
    {
        Slot.u.bits.DeviceNumber = DeviceNumber;
        for (FunctionNumber = 0; FunctionNumber < PCI_MAX_FUNCTION; FunctionNumber++)
        {
            Slot.u.bits.FunctionNumber = FunctionNumber;
            Device->MasterCapability = AgpFindMasterCapability(Bus, Slot.u.AsULONG);
            if (Device->MasterCapability != 0)
            {
                Device->MasterBus = Bus;
                Device->MasterSlot = Slot.u.AsULONG;
                return TRUE;
            }

            if (FunctionNumber == 0 && !(AgpReadConfig(Bus, Slot.u.AsULONG, FIELD_OFFSET(PCI_COMMON_CONFIG, CacheLineSize)) & (PCI_MULTIFUNCTION << 16)))
                break;
        }
    }

    return FALSE;
}

VOID
AgpWriteCommand(
    _In_ PAGP_DEVICE Device,
    _In_ ULONG Command)
{
    ASSERT(Device->MasterCapability != 0);
    AgpWriteConfig(Device->MasterBus, Device->MasterSlot, Device->MasterCapability + FIELD_OFFSET(PCI_AGP_CAPABILITY, AGPCommand), 0);
    AgpWriteTarget(Device, Device->Capability + FIELD_OFFSET(PCI_AGP_CAPABILITY, AGPCommand), sizeof(ULONG), 0);
    AgpWriteTarget(Device, Device->Capability + FIELD_OFFSET(PCI_AGP_CAPABILITY, AGPCommand), sizeof(ULONG), Command);
    AgpWriteConfig(Device->MasterBus, Device->MasterSlot, Device->MasterCapability + FIELD_OFFSET(PCI_AGP_CAPABILITY, AGPCommand), Command);
}

NTSTATUS
AgpProgramRate(
    _Inout_ PAGP_DEVICE Device,
    _In_ ULONG RateFlags)
{
    ULONG TargetStatus, MasterStatus, Command;
    KIRQL OldIrql;

    if (!AgpFindMaster(Device))
    {
        DPRINT1("No display adapter with AGP support\n");
        return STATUS_NOT_SUPPORTED;
    }

    TargetStatus = AgpReadTarget(Device, Device->Capability + FIELD_OFFSET(PCI_AGP_CAPABILITY, AGPStatus), sizeof(ULONG));
    MasterStatus = AgpReadConfig(Device->MasterBus,
                                 Device->MasterSlot,
                                 Device->MasterCapability + FIELD_OFFSET(PCI_AGP_CAPABILITY, AGPStatus));
    if (!AgpSelectCommand(TargetStatus, MasterStatus, RateFlags, &Command))
    {
        DPRINT1("No common AGP rate: chipset 0x%08lx, adapter 0x%08lx, requested 0x%lx\n", TargetStatus, MasterStatus, RateFlags);
        return STATUS_NOT_SUPPORTED;
    }

    KeAcquireSpinLock(&Device->HardwareLock, &OldIrql);
    AgpWriteCommand(Device, Command);
    Device->Command = Command;
    KeReleaseSpinLock(&Device->HardwareLock, OldIrql);

    DPRINT1("AGP %lux, command 0x%08lx (chipset 0x%08lx, adapter 0x%08lx)\n",
            (Command & MODE_RATE_MASK) * ((TargetStatus & MODE_AGP3) ? 4 : 1), Command, TargetStatus, MasterStatus);
    return STATUS_SUCCESS;
}
