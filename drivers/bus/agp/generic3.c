/*
 * PROJECT:     LiberNT AGP bus filter driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Chipsets with the extended AGP 3 capability
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp.h"

#define EXTENDED_OFFSET(Field) \
    (sizeof(PCI_AGP_CAPABILITY) + FIELD_OFFSET(PCI_AGP_EXTENDED_CAPABILITY, Field))

#define CONTROL_TLB_ENABLE      0x00000080
#define CONTROL_APERTURE_ENABLE 0x00000100

C_ASSERT(EXTENDED_OFFSET(AgpControl) == 0x10);
C_ASSERT(EXTENDED_OFFSET(ApertureSize) == 0x14);
C_ASSERT(EXTENDED_OFFSET(GartLow) == 0x18);

static
NTSTATUS
Generic3QueryAperture(
    _Inout_ PAGP_DEVICE Device)
{
    ULONG Size = AgpReadTarget(Device, Device->Capability + EXTENDED_OFFSET(ApertureSize), sizeof(USHORT));
    ULONG Ignored = ((Size & 0xF00) >> 2) | (Size & 0x3F);

    Device->ApertureBase.QuadPart = AgpReadTarget(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[0]), sizeof(ULONG)) &
                                    PCI_ADDRESS_MEMORY_ADDRESS_MASK;
    Device->AperturePages = ((~Ignored & 0x3FF) + 1) << (22 - PAGE_SHIFT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
Generic3FlushTlb(
    _In_ PAGP_DEVICE Device)
{
    ULONG Offset = Device->Capability + EXTENDED_OFFSET(AgpControl);
    ULONG Control = AgpReadTarget(Device, Offset, sizeof(ULONG));

    AgpWriteTarget(Device, Offset, sizeof(ULONG), Control & ~CONTROL_TLB_ENABLE);
    AgpWriteTarget(Device, Offset, sizeof(ULONG), Control | CONTROL_TLB_ENABLE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
Generic3Enable(
    _In_ PAGP_DEVICE Device)
{
    ULONG Offset = Device->Capability + EXTENDED_OFFSET(AgpControl);

    AgpWriteTarget(Device, Device->Capability + EXTENDED_OFFSET(GartLow), sizeof(ULONG), Device->TablePhysical.LowPart);
    AgpWriteTarget(Device,
                   Offset,
                   sizeof(ULONG),
                   AgpReadTarget(Device, Offset, sizeof(ULONG)) | CONTROL_TLB_ENABLE | CONTROL_APERTURE_ENABLE);
    return STATUS_SUCCESS;
}

static
VOID
Generic3Disable(
    _In_ PAGP_DEVICE Device)
{
    ULONG Offset = Device->Capability + EXTENDED_OFFSET(AgpControl);

    AgpWriteTarget(Device,
                   Offset,
                   sizeof(ULONG),
                   AgpReadTarget(Device, Offset, sizeof(ULONG)) & ~(CONTROL_TLB_ENABLE | CONTROL_APERTURE_ENABLE));
    AgpWriteTarget(Device, Device->Capability + EXTENDED_OFFSET(GartLow), sizeof(ULONG), 0);
}

const AGP_BACKEND AgpGeneric3Backend =
{
    Generic3QueryAperture,
    Generic3Enable,
    Generic3Disable,
    Generic3FlushTlb,
    0,
    FALSE
};
