/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The parts of a split USB transfer cover a buffer that does not start on a page boundary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/trfsplit.c"
#include <hostrt.h>

#define PAGES 5
#define PART_LENGTH PAGE_SIZE

static union
{
    USBPORT_TRANSFER Transfer;
    UCHAR Space[sizeof(USBPORT_TRANSFER) + PAGES * sizeof(USBPORT_SCATTER_GATHER_ELEMENT)];
} Whole, Part;

/* Pages far apart, so that a wrong page or offset gives a wrong address */
static ULONG Physical(ULONG FirstOffset, ULONG Offset)
{
    ULONG Va = FirstOffset + Offset;

    return 0x100000 * (Va / PAGE_SIZE + 1) + Va % PAGE_SIZE;
}

static VOID Check(ULONG FirstOffset, ULONG Length)
{
    PUSBPORT_SCATTER_GATHER_LIST List = &Whole.Transfer.SgList;
    ULONG Offset, Remain = Length, SgIdx = 0, SgOffset = 0, i;

    RtlZeroMemory(&Whole, sizeof(Whole));
    Whole.Transfer.TransferParameters.TransferBufferLength = Length;
    for (Offset = 0; Offset < Length; List->SgElementCount++)
    {
        PUSBPORT_SCATTER_GATHER_ELEMENT Element = &List->SgElement[List->SgElementCount];

        Element->SgOffset = Offset;
        Element->SgPhysicalAddress.LowPart = Physical(FirstOffset, Offset);
        Element->SgTransferLength = min(PAGE_SIZE - (FirstOffset + Offset) % PAGE_SIZE, Length - Offset);
        Offset += Element->SgTransferLength;
    }

    for (Offset = 0; Remain != 0; Offset += Part.Transfer.TransferParameters.TransferBufferLength)
    {
        ULONG Covered = 0;

        Part = Whole;
        Remain = USBPORT_MakeSplitTransfer(NULL, &Whole.Transfer, &Part.Transfer, PART_LENGTH,
                                           &SgIdx, &SgOffset, Remain, Offset);
        for (i = 0; i < Part.Transfer.SgList.SgElementCount; i++)
        {
            PUSBPORT_SCATTER_GATHER_ELEMENT Element = &Part.Transfer.SgList.SgElement[i];

            HOST_CHECK_MSG(Element->SgOffset == Covered, "start %x, part at %x: piece %u is at %x, not %x",
                           (unsigned)FirstOffset, (unsigned)Offset, (unsigned)i,
                           (unsigned)Element->SgOffset, (unsigned)Covered);
            HOST_CHECK(Element->SgPhysicalAddress.LowPart == Physical(FirstOffset, Offset + Covered));
            Covered += Element->SgTransferLength;
        }
        HOST_CHECK_MSG(Covered == Part.Transfer.TransferParameters.TransferBufferLength,
                       "start %x, part at %x: the pieces hold %x of %x bytes", (unsigned)FirstOffset,
                       (unsigned)Offset, (unsigned)Covered,
                       (unsigned)Part.Transfer.TransferParameters.TransferBufferLength);
        if (Part.Transfer.TransferParameters.TransferBufferLength == 0)
            break;
    }
    HOST_CHECK_MSG(Offset == Length, "start %x: the parts hold %x of %x bytes", (unsigned)FirstOffset,
                   (unsigned)Offset, (unsigned)Length);
}

int main(void)
{
    Check(0, 4 * PAGE_SIZE);
    Check(0x800, 4 * PAGE_SIZE);
    Check(0xC00, 4 * PAGE_SIZE);
    Check(0x400, 4 * PAGE_SIZE);
    Check(0xC00, 2 * PAGE_SIZE + 0x200);
    return HOST_CHECK_DONE();
}
