/*
 * PROJECT:     LiberNT AGP bus filter driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Table of supported chipsets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp.h"

#define INTEL_440(Id)       { 0x8086, Id, &AgpIntelBackend, 0x92, 0x07, MAXULONG }
#define INTEL_8XX(Id)       { 0x8086, Id, &AgpIntelBackend, 0xC8, 0xFF, MAXULONG }
#define SIMPLE(Vendor, Id, Backend) { Vendor, Id, &Backend, 0, 0, MAXULONG }

static const AGP_CHIPSET AgpChipsets[] =
{
    INTEL_440(0x7180),
    INTEL_440(0x7190),
    INTEL_440(0x71A0),
    { 0x8086, 0x1130, &AgpIntelBackend, 0, 0, 0x1FFFFFFF },
    { 0x8086, 0x1A21, &AgpIntelBackend, 0xC9, 0xC0, MAXULONG },
    INTEL_8XX(0x1A30),
    INTEL_8XX(0x2500),
    INTEL_8XX(0x2501),
    INTEL_8XX(0x2530),
    INTEL_8XX(0x2531),
    INTEL_8XX(0x2550),
    INTEL_8XX(0x255D),
    INTEL_8XX(0x2560),
    INTEL_8XX(0x2570),
    INTEL_8XX(0x2578),
    INTEL_8XX(0x3340),
    SIMPLE(0x8086, 0x3575, AgpIntelBackend),
    SIMPLE(0x8086, 0x3580, AgpIntelBackend),

    SIMPLE(0x1106, 0x0198, AgpViaBackend),
    SIMPLE(0x1106, 0x0259, AgpViaBackend),
    SIMPLE(0x1106, 0x0269, AgpViaBackend),
    SIMPLE(0x1106, 0x0296, AgpViaBackend),
    SIMPLE(0x1106, 0x0305, AgpViaBackend),
    SIMPLE(0x1106, 0x0314, AgpViaBackend),
    SIMPLE(0x1106, 0x0391, AgpViaBackend),
    SIMPLE(0x1106, 0x0501, AgpViaBackend),
    SIMPLE(0x1106, 0x0597, AgpViaBackend),
    SIMPLE(0x1106, 0x0598, AgpViaBackend),
    SIMPLE(0x1106, 0x0601, AgpViaBackend),
    SIMPLE(0x1106, 0x0605, AgpViaBackend),
    SIMPLE(0x1106, 0x0691, AgpViaBackend),
    SIMPLE(0x1106, 0x3091, AgpViaBackend),
    SIMPLE(0x1106, 0x3099, AgpViaBackend),
    SIMPLE(0x1106, 0x3101, AgpViaBackend),
    SIMPLE(0x1106, 0x3112, AgpViaBackend),
    SIMPLE(0x1106, 0x3116, AgpViaBackend),
    SIMPLE(0x1106, 0x3123, AgpViaBackend),
    SIMPLE(0x1106, 0x3128, AgpViaBackend),
    SIMPLE(0x1106, 0x3148, AgpViaBackend),
    SIMPLE(0x1106, 0x3156, AgpViaBackend),
    SIMPLE(0x1106, 0x3168, AgpViaBackend),
    SIMPLE(0x1106, 0x3189, AgpViaBackend),
    SIMPLE(0x1106, 0x3205, AgpViaBackend),
    SIMPLE(0x1106, 0x3208, AgpViaBackend),
    SIMPLE(0x1106, 0x3258, AgpViaBackend),
    SIMPLE(0x1106, 0xB198, AgpViaBackend),

    SIMPLE(0x1039, 0x0530, AgpSisBackend),
    SIMPLE(0x1039, 0x0540, AgpSisBackend),
    SIMPLE(0x1039, 0x0550, AgpSisBackend),
    SIMPLE(0x1039, 0x0620, AgpSisBackend),
    SIMPLE(0x1039, 0x0630, AgpSisBackend),
    SIMPLE(0x1039, 0x0645, AgpSisBackend),
    SIMPLE(0x1039, 0x0646, AgpSisBackend),
    SIMPLE(0x1039, 0x0648, AgpSisBackend),
    SIMPLE(0x1039, 0x0650, AgpSisBackend),
    SIMPLE(0x1039, 0x0651, AgpSisBackend),
    SIMPLE(0x1039, 0x0655, AgpSisBackend),
    SIMPLE(0x1039, 0x0661, AgpSisBackend),
    SIMPLE(0x1039, 0x0730, AgpSisBackend),
    SIMPLE(0x1039, 0x0735, AgpSisBackend),
    SIMPLE(0x1039, 0x0740, AgpSisBackend),
    SIMPLE(0x1039, 0x0741, AgpSisBackend),
    SIMPLE(0x1039, 0x0745, AgpSisBackend),
    SIMPLE(0x1039, 0x0746, AgpSisBackend),
    SIMPLE(0x1039, 0x5591, AgpSisBackend),

    SIMPLE(0x1022, 0x7006, AgpAmdBackend),
    SIMPLE(0x1022, 0x700C, AgpAmdBackend),
    SIMPLE(0x1022, 0x700E, AgpAmdBackend),

    SIMPLE(0x1022, 0x7454, AgpAmd64Backend),
    SIMPLE(0x1039, 0x0755, AgpAmd64Backend),
    SIMPLE(0x1039, 0x0760, AgpAmd64Backend),
    SIMPLE(0x1106, 0x0204, AgpAmd64Backend),
    SIMPLE(0x1106, 0x0238, AgpAmd64Backend),
    SIMPLE(0x1106, 0x0282, AgpAmd64Backend),
    SIMPLE(0x1106, 0x3188, AgpAmd64Backend),
};

const AGP_CHIPSET *
AgpFindChipset(
    _In_ USHORT VendorId,
    _In_ USHORT DeviceId)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(AgpChipsets); i++)
    {
        if (AgpChipsets[i].VendorId == VendorId && AgpChipsets[i].DeviceId == DeviceId)
            return &AgpChipsets[i];
    }

    return NULL;
}
