/*
 * PROJECT:     LiberNT AGP bus filter driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     VIA chipsets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp.h"

#define VIA_GARTCTRL        0x80
#define VIA_APSIZE          0x84
#define VIA_ATTBASE         0x88
#define VIA_AGPSEL          0xFD

#define GARTCTRL_ENABLE     0x0000000F
#define GARTCTRL_FLUSH      0x00000080
#define ATTBASE_ENABLE      0x00000003
#define AGPSEL_VERSION_2    0x02

static
NTSTATUS
ViaQueryAperture(
    _Inout_ PAGP_DEVICE Device)
{
    if (Device->Major >= 3 && !(AgpReadTarget(Device, VIA_AGPSEL, sizeof(UCHAR)) & AGPSEL_VERSION_2))
    {
        Device->Backend = &AgpGeneric3Backend;
        return Device->Backend->QueryAperture(Device);
    }

    Device->ApertureBase.QuadPart = AgpReadTarget(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[0]), sizeof(ULONG)) &
                                    PCI_ADDRESS_MEMORY_ADDRESS_MASK;
    Device->AperturePages = ((~AgpReadTarget(Device, VIA_APSIZE, sizeof(UCHAR)) & 0xFF) + 1) << (20 - PAGE_SHIFT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
ViaFlushTlb(
    _In_ PAGP_DEVICE Device)
{
    AgpWriteTarget(Device, VIA_GARTCTRL, sizeof(ULONG), GARTCTRL_ENABLE | GARTCTRL_FLUSH);
    AgpWriteTarget(Device, VIA_GARTCTRL, sizeof(ULONG), GARTCTRL_ENABLE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
ViaEnable(
    _In_ PAGP_DEVICE Device)
{
    AgpWriteTarget(Device, VIA_ATTBASE, sizeof(ULONG), Device->TablePhysical.LowPart | ATTBASE_ENABLE);
    AgpWriteTarget(Device, VIA_GARTCTRL, sizeof(ULONG), GARTCTRL_ENABLE);
    return STATUS_SUCCESS;
}

static
VOID
ViaDisable(
    _In_ PAGP_DEVICE Device)
{
    AgpWriteTarget(Device, VIA_GARTCTRL, sizeof(ULONG), 0);
    AgpWriteTarget(Device, VIA_ATTBASE, sizeof(ULONG), 0);
}

const AGP_BACKEND AgpViaBackend =
{
    ViaQueryAperture,
    ViaEnable,
    ViaDisable,
    ViaFlushTlb,
    0,
    FALSE
};
