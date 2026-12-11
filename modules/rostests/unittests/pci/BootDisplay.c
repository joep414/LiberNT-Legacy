/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A removed boot display keeps decoding and stays powered
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include "pcitest.h"

START_TEST(BootDisplay)
{
    /* The VGA controller firmware drove the screen with */
    ok_int(PciKeepsDecodesOnRemove(PCI_CLASS_DISPLAY_CTLR, PCI_SUBCLASS_VID_VGA_CTLR, PCI_ENABLE_MEMORY_SPACE, FALSE), TRUE);
    ok_int(PciKeepsDecodesOnRemove(PCI_CLASS_DISPLAY_CTLR, PCI_SUBCLASS_VID_VGA_CTLR, PCI_ENABLE_IO_SPACE, FALSE), TRUE);
    ok_int(PciKeepsDecodesOnRemove(PCI_CLASS_PRE_20, PCI_SUBCLASS_PRE_20_VGA, PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE, FALSE), TRUE);

    /* A VGA controller firmware left without decodes never showed the boot screen */
    ok_int(PciKeepsDecodesOnRemove(PCI_CLASS_DISPLAY_CTLR, PCI_SUBCLASS_VID_VGA_CTLR, 0, FALSE), FALSE);
    ok_int(PciKeepsDecodesOnRemove(PCI_CLASS_DISPLAY_CTLR, PCI_SUBCLASS_VID_VGA_CTLR, PCI_ENABLE_BUS_MASTER, FALSE), FALSE);

    /* Display controllers that are not VGA, and other devices, are quieted */
    ok_int(PciKeepsDecodesOnRemove(PCI_CLASS_DISPLAY_CTLR, PCI_SUBCLASS_VID_3D_CTLR, PCI_ENABLE_MEMORY_SPACE, FALSE), FALSE);
    ok_int(PciKeepsDecodesOnRemove(PCI_CLASS_PRE_20, PCI_SUBCLASS_PRE_20_NON_VGA, PCI_ENABLE_MEMORY_SPACE, FALSE), FALSE);
    ok_int(PciKeepsDecodesOnRemove(PCI_CLASS_MASS_STORAGE_CTLR, 0, PCI_ENABLE_MEMORY_SPACE, FALSE), FALSE);

    /* The kernel debugger device keeps decoding whatever it is */
    ok_int(PciKeepsDecodesOnRemove(PCI_CLASS_MASS_STORAGE_CTLR, 0, 0, TRUE), TRUE);
}
