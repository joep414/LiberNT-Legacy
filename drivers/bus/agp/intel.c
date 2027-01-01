/*
 * PROJECT:     LiberNT AGP bus filter driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Intel chipsets with an AGP slot
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp.h"

#define INTEL_APBASE        0x10
#define INTEL_APCONT        0x51
#define INTEL_AGPCTRL       0xB0
#define INTEL_ATTBASE       0xB8

#define APCONT_ENABLE       0x02
#define AGPCTRL_TLB_ENABLE  0x00000080
#define AGPCTRL_ORDER_MASK  0x0000A000

static
NTSTATUS
IntelQueryAperture(
    _Inout_ PAGP_DEVICE Device)
{
    ULONG Base = AgpReadTarget(Device, INTEL_APBASE, sizeof(ULONG));
    ULONG Mask;

    AgpWriteTarget(Device, INTEL_APBASE, sizeof(ULONG), MAXULONG);
    Mask = AgpReadTarget(Device, INTEL_APBASE, sizeof(ULONG)) & PCI_ADDRESS_MEMORY_ADDRESS_MASK;
    AgpWriteTarget(Device, INTEL_APBASE, sizeof(ULONG), Base);

    Device->ApertureBase.QuadPart = Base & PCI_ADDRESS_MEMORY_ADDRESS_MASK;
    Device->AperturePages = (0 - Mask) >> PAGE_SHIFT;
    return STATUS_SUCCESS;
}

static
NTSTATUS
IntelFlushTlb(
    _In_ PAGP_DEVICE Device)
{
    ULONG Control = AgpReadTarget(Device, INTEL_AGPCTRL, sizeof(ULONG));

    AgpWriteTarget(Device, INTEL_AGPCTRL, sizeof(ULONG), Control & ~AGPCTRL_TLB_ENABLE);
    AgpWriteTarget(Device, INTEL_AGPCTRL, sizeof(ULONG), Control | AGPCTRL_TLB_ENABLE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
IntelEnable(
    _In_ PAGP_DEVICE Device)
{
    ULONG Control = AgpReadTarget(Device, INTEL_AGPCTRL, sizeof(ULONG)) & ~AGPCTRL_TLB_ENABLE;

    if ((Control & AGPCTRL_ORDER_MASK) != 0)
        Control |= AGPCTRL_ORDER_MASK;

    AgpWriteTarget(Device, INTEL_AGPCTRL, sizeof(ULONG), Control);
    AgpWriteTarget(Device, INTEL_ATTBASE, sizeof(ULONG), Device->TablePhysical.LowPart);
    AgpWriteTarget(Device, INTEL_AGPCTRL, sizeof(ULONG), Control | AGPCTRL_TLB_ENABLE);
    AgpWriteTarget(Device, INTEL_APCONT, sizeof(UCHAR), AgpReadTarget(Device, INTEL_APCONT, sizeof(UCHAR)) | APCONT_ENABLE);
    if (Device->Chipset->ErrorOffset != 0)
        AgpWriteTarget(Device, Device->Chipset->ErrorOffset, sizeof(UCHAR), Device->Chipset->ErrorClear);
    return STATUS_SUCCESS;
}

static
VOID
IntelDisable(
    _In_ PAGP_DEVICE Device)
{
    AgpWriteTarget(Device, INTEL_APCONT, sizeof(UCHAR), AgpReadTarget(Device, INTEL_APCONT, sizeof(UCHAR)) & ~APCONT_ENABLE);
    AgpWriteTarget(Device, INTEL_AGPCTRL, sizeof(ULONG), AgpReadTarget(Device, INTEL_AGPCTRL, sizeof(ULONG)) & ~AGPCTRL_TLB_ENABLE);
    AgpWriteTarget(Device, INTEL_ATTBASE, sizeof(ULONG), 0);
}

const AGP_BACKEND AgpIntelBackend =
{
    IntelQueryAperture,
    IntelEnable,
    IntelDisable,
    IntelFlushTlb,
    0x17,
    FALSE
};
