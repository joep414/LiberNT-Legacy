/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A bridge with VGA Enable forwards the legacy VGA ranges
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include "pcitest.h"

START_TEST(BridgeVga)
{
    BOOLEAN IsPort;
    ULONGLONG Start;
    ULONG Length;

    /* A bridge without VGA Enable forwards no legacy VGA range */
    ok_int(PciBridgeVgaRangeCount(0), 0);
    ok_int(PciBridgeVgaRangeCount(PCI_ENABLE_BRIDGE_ISA), 0);

    /* VGA Enable forwards the frame buffer and both register blocks */
    ok_int(PciBridgeVgaRangeCount(PCI_ENABLE_BRIDGE_VGA), 3);
    ok_int(PciBridgeVgaRangeCount(PCI_ENABLE_BRIDGE_VGA | PCI_ENABLE_BRIDGE_ISA), 3);

    PciBridgeVgaRange(0, &IsPort, &Start, &Length);
    ok_int(IsPort, FALSE);
    ok_int((ULONG)Start, 0xA0000);
    ok_int(Length, 0x20000);

    PciBridgeVgaRange(1, &IsPort, &Start, &Length);
    ok_int(IsPort, TRUE);
    ok_int((ULONG)Start, 0x3B0);
    ok_int(Length, 0xC);

    PciBridgeVgaRange(2, &IsPort, &Start, &Length);
    ok_int(IsPort, TRUE);
    ok_int((ULONG)Start, 0x3C0);
    ok_int(Length, 0x20);
}
