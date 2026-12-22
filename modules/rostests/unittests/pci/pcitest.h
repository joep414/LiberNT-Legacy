/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WDK PCI constants for the PCI bus driver policy tests
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

#include <apitest.h>

#define PCI_ENABLE_IO_SPACE         0x0001
#define PCI_ENABLE_MEMORY_SPACE     0x0002
#define PCI_ENABLE_BUS_MASTER       0x0004
#define PCI_ENABLE_BRIDGE_ISA       0x0004
#define PCI_ENABLE_BRIDGE_VGA       0x0008
#define PCI_CLASS_PRE_20            0x00
#define PCI_CLASS_MASS_STORAGE_CTLR 0x01
#define PCI_CLASS_DISPLAY_CTLR      0x03
#define PCI_SUBCLASS_PRE_20_NON_VGA 0x00
#define PCI_SUBCLASS_PRE_20_VGA     0x01
#define PCI_SUBCLASS_VID_VGA_CTLR   0x00
#define PCI_SUBCLASS_VID_3D_CTLR    0x02

#define ASSERT(Expression) ok((Expression), "%s\n", #Expression)

#include <pcipolicy.h>
