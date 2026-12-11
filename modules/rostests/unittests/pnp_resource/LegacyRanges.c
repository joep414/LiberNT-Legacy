/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fixed legacy ranges are not bounded by the windows of a bridge
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>

#define CmResourceTypePort        1
#define CmResourceTypeInterrupt   2
#define CmResourceTypeMemory      3
#define CmResourceTypeMemoryLarge 7

#include <pnplegacy.h>

START_TEST(LegacyRanges)
{
    /* The legacy ranges an XPDM display miniport reports */
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypeMemory, 0xC0000, 0xCFFFF, 0x10000), TRUE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypeMemory, 0xA0000, 0xBFFFF, 0x20000), TRUE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypePort, 0x3B0, 0x3BB, 0xC), TRUE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypePort, 0x3C0, 0x3DF, 0x20), TRUE);

    /* The edges of the legacy regions */
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypeMemory, 0xF0000, 0xFFFFF, 0x10000), TRUE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypeMemory, 0x9F000, 0xA0FFF, 0x2000), FALSE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypeMemory, 0xFF000, 0x100FFF, 0x2000), FALSE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypePort, 0x0, 0x3FF, 0x400), TRUE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypePort, 0x3F8, 0x407, 0x10), FALSE);

    /* A relocatable requirement is still placed inside the windows */
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypeMemory, 0xA0000, 0xFFFFF, 0x10000), FALSE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypePort, 0x100, 0x3FF, 0x8), FALSE);

    /* Ranges above the legacy regions and other types */
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypeMemory, 0x90000000, 0x93FFFFFF, 0x4000000), FALSE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypePort, 0x2000, 0x207F, 0x80), FALSE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypeMemoryLarge, 0xC0000, 0xCFFFF, 0x10000), FALSE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypeInterrupt, 0x14, 0x14, 1), FALSE);

    /* Malformed requirements */
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypeMemory, 0xC0000, 0xC0000, 0), FALSE);
    ok_int(IopIsFixedLegacyRequirement(CmResourceTypeMemory, 0xCFFFF, 0xC0000, 0x10000), FALSE);
}
