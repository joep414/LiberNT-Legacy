/*
 * PROJECT:     LiberNT PCI bus driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decides which devices keep decoding when their device node goes away
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

static inline
BOOLEAN
PciIsVgaClass(
    _In_ UCHAR BaseClass,
    _In_ UCHAR SubClass)
{
    return (BaseClass == PCI_CLASS_DISPLAY_CTLR && SubClass == PCI_SUBCLASS_VID_VGA_CTLR) ||
           (BaseClass == PCI_CLASS_PRE_20 && SubClass == PCI_SUBCLASS_PRE_20_VGA);
}

static inline
BOOLEAN
PciKeepsDecodesOnRemove(
    _In_ UCHAR BaseClass,
    _In_ UCHAR SubClass,
    _In_ USHORT FirmwareCommand,
    _In_ BOOLEAN IsDebuggingDevice)
{
    if (IsDebuggingDevice)
        return TRUE;

    return PciIsVgaClass(BaseClass, SubClass) &&
           (FirmwareCommand & (PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE)) != 0;
}

static inline
ULONG
PciBridgeVgaRangeCount(
    _In_ USHORT BridgeControl)
{
    return (BridgeControl & PCI_ENABLE_BRIDGE_VGA) ? 3 : 0;
}

static inline
VOID
PciBridgeVgaRange(
    _In_ ULONG Index,
    _Out_ BOOLEAN *IsPort,
    _Out_ ULONGLONG *Start,
    _Out_ ULONG *Length)
{
    static const struct
    {
        BOOLEAN IsPort;
        ULONG Start;
        ULONG Length;
    } Ranges[] =
    {
        { FALSE, 0xA0000, 0x20000 },
        { TRUE, 0x3B0, 0xC },
        { TRUE, 0x3C0, 0x20 },
    };

    ASSERT(Index < RTL_NUMBER_OF(Ranges));
    *IsPort = Ranges[Index].IsPort;
    *Start = Ranges[Index].Start;
    *Length = Ranges[Index].Length;
}
