/*
 * PROJECT:     LiberNT AGP bus filter driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SiS chipsets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp.h"

#define SIS_ATTBASE         0x90
#define SIS_WINCTRL         0x94
#define SIS_TLBCTRL         0x97
#define SIS_TLBFLUSH        0x98

#define WINCTRL_ENABLE      0x03
#define WINCTRL_SIZE        0x70
#define TLBCTRL_ENABLE      0x05
#define TLBFLUSH_ALL        0x02

static
NTSTATUS
SisQueryAperture(
    _Inout_ PAGP_DEVICE Device)
{
    if (Device->Major == 3 && Device->Minor >= 5)
    {
        Device->Backend = &AgpGeneric3Backend;
        return Device->Backend->QueryAperture(Device);
    }

    Device->ApertureBase.QuadPart = AgpReadTarget(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[0]), sizeof(ULONG)) &
                                    PCI_ADDRESS_MEMORY_ADDRESS_MASK;
    Device->AperturePages = 1UL << (((AgpReadTarget(Device, SIS_WINCTRL, sizeof(UCHAR)) & WINCTRL_SIZE) >> 4) + 22 - PAGE_SHIFT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
SisFlushTlb(
    _In_ PAGP_DEVICE Device)
{
    AgpWriteTarget(Device, SIS_TLBFLUSH, sizeof(UCHAR), TLBFLUSH_ALL);
    return STATUS_SUCCESS;
}

static
NTSTATUS
SisEnable(
    _In_ PAGP_DEVICE Device)
{
    AgpWriteTarget(Device, SIS_ATTBASE, sizeof(ULONG), Device->TablePhysical.LowPart);
    AgpWriteTarget(Device, SIS_WINCTRL, sizeof(UCHAR), AgpReadTarget(Device, SIS_WINCTRL, sizeof(UCHAR)) | WINCTRL_ENABLE);
    AgpWriteTarget(Device, SIS_TLBCTRL, sizeof(UCHAR), TLBCTRL_ENABLE);
    return STATUS_SUCCESS;
}

static
VOID
SisDisable(
    _In_ PAGP_DEVICE Device)
{
    AgpWriteTarget(Device, SIS_WINCTRL, sizeof(UCHAR), AgpReadTarget(Device, SIS_WINCTRL, sizeof(UCHAR)) & ~WINCTRL_ENABLE);
    AgpWriteTarget(Device, SIS_TLBCTRL, sizeof(UCHAR), 0);
}

const AGP_BACKEND AgpSisBackend =
{
    SisQueryAperture,
    SisEnable,
    SisDisable,
    SisFlushTlb,
    0,
    FALSE
};
