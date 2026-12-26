/* What drivers/bus/pci/pcipolicy.h uses, which the power sequencing itself does not */
#pragma once

#define PCI_CLASS_PRE_20            0x00
#define PCI_SUBCLASS_PRE_20_VGA     0x01
#define PCI_CLASS_DISPLAY_CTLR      0x03
#define PCI_SUBCLASS_VID_VGA_CTLR   0x00
#define PCI_ENABLE_BRIDGE_VGA       0x0008

#ifndef ASSERT
#define ASSERT(Expression) ((void)0)
#endif
