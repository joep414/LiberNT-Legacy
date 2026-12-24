/*
 * PROJECT:     LiberNT USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Isochronous transfers, at high speed (iTD) and split for a transaction translator (siTD)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci.h"

#define NDEBUG
#include <debug.h>

/* The controller may still hold the descriptors of the frame it is in and of the next one */
#define EHCI_ISO_SCHEDULE_DELAY  2

static
PEHCI_HCD_ISO_TD
EHCI_GetIsoTD(IN PEHCI_ENDPOINT EhciEndpoint,
              IN ULONG Index)
{
    ASSERT(EhciEndpoint->MaxTDs != 0);
    return &EhciEndpoint->FirstIsoTD[Index & (EhciEndpoint->MaxTDs - 1)];
}

/* A frame that is further ahead than the frame list reaches belongs to a count from before the controller restarted */
static
BOOLEAN
EHCI_IsFrameOver(IN ULONG Frame,
                 IN ULONG CurrentFrame)
{
    return Frame - CurrentFrame > EHCI_FRAME_LIST_MAX_ENTRIES;
}

static
ULONG
EHCI_GetIsoPacketsPerTD(IN PEHCI_ENDPOINT EhciEndpoint)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &EhciEndpoint->EndpointProperties;

    if (Properties->DeviceSpeed != UsbHighSpeed || Properties->Period >= EHCI_MICROFRAMES)
        return 1;

    return EHCI_MICROFRAMES / Properties->Period;
}

static
ULONG
EHCI_GetIsoFramesPerTD(IN PEHCI_ENDPOINT EhciEndpoint)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &EhciEndpoint->EndpointProperties;

    if (Properties->DeviceSpeed != UsbHighSpeed || Properties->Period <= EHCI_MICROFRAMES)
        return 1;

    return Properties->Period / EHCI_MICROFRAMES;
}

static
ULONG
EHCI_GetIsoFirstMicroframe(IN PEHCI_ENDPOINT EhciEndpoint)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &EhciEndpoint->EndpointProperties;
    ULONG Microframe;

    ASSERT(Properties->DeviceSpeed == UsbHighSpeed);
    ASSERT(Properties->InterruptScheduleMask != 0);

    if (Properties->Period == 1)
        return 0;

    for (Microframe = 0; !(Properties->InterruptScheduleMask & (1 << Microframe)); Microframe++);

    ASSERT(Microframe < min(Properties->Period, EHCI_MICROFRAMES));
    return Microframe;
}

static
ULONG
EHCI_GetIsoAddress(IN PUSBPORT_SCATTER_GATHER_LIST SgList,
                   IN ULONG Offset)
{
    PUSBPORT_SCATTER_GATHER_ELEMENT SgElement;
    ULONG ix;

    for (ix = 0; ix < SgList->SgElementCount; ix++)
    {
        SgElement = &SgList->SgElement[ix];

        if (Offset >= SgElement->SgOffset &&
            Offset - SgElement->SgOffset < SgElement->SgTransferLength)
        {
            ASSERT(SgElement->SgPhysicalAddress.HighPart == 0);
            return SgElement->SgPhysicalAddress.LowPart + Offset - SgElement->SgOffset;
        }
    }

    ASSERT(FALSE);
    return 0;
}

static
VOID
EHCI_LinkIsoTD(IN PEHCI_EXTENSION EhciExtension,
               IN PEHCI_ENDPOINT EhciEndpoint,
               IN PEHCI_HCD_ISO_TD TD)
{
    ULONG Slot = TD->Frame & EHCI_FRINDEX_INDEX_MASK;
    EHCI_LINK_POINTER Link;

    ASSERT(!(TD->TdFlags & EHCI_ISO_TD_FLAG_IN_SCHEDULE));
    ASSERT(TD->EhciTransfer != NULL);

    TD->NextFrameTD = EhciExtension->IsoFrameTD[Slot];
    TD->NextLink.AsULONG = EhciExtension->HcResourcesVA->PeriodicFrameList[Slot];

    Link.AsULONG = TD->PhysicalAddress;
    if (EhciEndpoint->EndpointProperties.DeviceSpeed == UsbHighSpeed)
        Link.Type = EHCI_LINK_TYPE_iTD;
    else
        Link.Type = EHCI_LINK_TYPE_siTD;

    KeMemoryBarrier();
    EhciExtension->HcResourcesVA->PeriodicFrameList[Slot] = Link.AsULONG;

    EhciExtension->IsoFrameTD[Slot] = TD;
    TD->TdFlags |= EHCI_ISO_TD_FLAG_IN_SCHEDULE;
}

/* The link of the descriptor itself stays, for a controller that is on it now */
static
VOID
EHCI_UnlinkIsoTD(IN PEHCI_EXTENSION EhciExtension,
                 IN PEHCI_HCD_ISO_TD TD)
{
    ULONG Slot = TD->Frame & EHCI_FRINDEX_INDEX_MASK;
    PEHCI_HCD_ISO_TD PrevTD;

    if (!(TD->TdFlags & EHCI_ISO_TD_FLAG_IN_SCHEDULE))
        return;

    TD->TdFlags &= ~EHCI_ISO_TD_FLAG_IN_SCHEDULE;

    if (EhciExtension->IsoFrameTD[Slot] == TD)
    {
        ASSERT((EhciExtension->HcResourcesVA->PeriodicFrameList[Slot] & LINK_POINTER_MASK) == TD->PhysicalAddress);

        EhciExtension->IsoFrameTD[Slot] = TD->NextFrameTD;
        EhciExtension->HcResourcesVA->PeriodicFrameList[Slot] = TD->NextLink.AsULONG;
    }
    else
    {
        for (PrevTD = EhciExtension->IsoFrameTD[Slot];
             PrevTD && PrevTD->NextFrameTD != TD;
             PrevTD = PrevTD->NextFrameTD);

        /* A controller that restarted has new and empty lists */
        if (PrevTD)
        {
            ASSERT((PrevTD->NextLink.AsULONG & LINK_POINTER_MASK) == TD->PhysicalAddress);

            PrevTD->NextFrameTD = TD->NextFrameTD;
            PrevTD->NextLink.AsULONG = TD->NextLink.AsULONG;
        }
    }

    TD->NextFrameTD = NULL;
    KeMemoryBarrier();
}

/* Descriptors are used in their order. One is free again when the controller has left its frame. */
static
VOID
EHCI_ReclaimIsoTDs(IN PEHCI_ENDPOINT EhciEndpoint,
                   IN ULONG CurrentFrame)
{
    while (EhciEndpoint->IsoDone != EhciEndpoint->IsoTail &&
           !EHCI_GetIsoTD(EhciEndpoint, EhciEndpoint->IsoDone)->EhciTransfer)
    {
        EhciEndpoint->IsoDone++;
    }

    while (EhciEndpoint->IsoHead != EhciEndpoint->IsoDone &&
           EHCI_IsFrameOver(EHCI_GetIsoTD(EhciEndpoint, EhciEndpoint->IsoHead)->Frame, CurrentFrame))
    {
        ASSERT(!(EHCI_GetIsoTD(EhciEndpoint, EhciEndpoint->IsoHead)->TdFlags & EHCI_ISO_TD_FLAG_IN_SCHEDULE));
        EhciEndpoint->IsoHead++;
    }

    ASSERT(EhciEndpoint->IsoDone - EhciEndpoint->IsoHead <= EhciEndpoint->MaxTDs);
    ASSERT(EhciEndpoint->IsoTail - EhciEndpoint->IsoHead <= EhciEndpoint->MaxTDs);
}

MPSTATUS
NTAPI
EHCI_OpenIsoEndpoint(IN PEHCI_EXTENSION EhciExtension,
                     IN PUSBPORT_ENDPOINT_PROPERTIES EndpointProperties,
                     IN PEHCI_ENDPOINT EhciEndpoint)
{
    PEHCI_HCD_ISO_TD TD;
    ULONG ix;

    UNREFERENCED_PARAMETER(EhciExtension);

    if (EndpointProperties->Period == 0 ||
        (EndpointProperties->Period & (EndpointProperties->Period - 1)) != 0 ||
        EndpointProperties->InterruptScheduleMask == 0)
    {
        DPRINT1("EHCI_OpenIsoEndpoint: no schedule, period %u, start splits %x\n",
                EndpointProperties->Period,
                EndpointProperties->InterruptScheduleMask);
        return MP_STATUS_FAILURE;
    }

    if (EndpointProperties->DeviceSpeed != UsbHighSpeed &&
        EndpointProperties->Period != ENDPOINT_INTERRUPT_1ms)
    {
        return MP_STATUS_NOT_SUPPORTED;
    }

    if (EndpointProperties->MaxPacketSize > (EndpointProperties->DeviceSpeed == UsbHighSpeed ? 1024 : 1023))
    {
        DPRINT1("EHCI_OpenIsoEndpoint: packets of %lu bytes\n", EndpointProperties->MaxPacketSize);
        return MP_STATUS_FAILURE;
    }

    EhciEndpoint->DmaBufferVA = (PVOID)EndpointProperties->BufferVA;
    EhciEndpoint->DmaBufferPA = EndpointProperties->BufferPA;
    EhciEndpoint->FirstIsoTD = EhciEndpoint->DmaBufferVA;
    EhciEndpoint->MaxTDs = EndpointProperties->BufferLength / sizeof(EHCI_HCD_ISO_TD);

    /* The port driver adds the rest of the last page to the length, and the free running indexes need a power of two */
    while (EhciEndpoint->MaxTDs & (EhciEndpoint->MaxTDs - 1))
        EhciEndpoint->MaxTDs &= EhciEndpoint->MaxTDs - 1;

    ASSERT((EhciEndpoint->DmaBufferPA & ~LINK_POINTER_MASK) == 0);
    ASSERT(EhciEndpoint->MaxTDs != 0);
    ASSERT((EhciEndpoint->MaxTDs & (EhciEndpoint->MaxTDs - 1)) == 0);

    RtlZeroMemory(EhciEndpoint->FirstIsoTD, EhciEndpoint->MaxTDs * sizeof(EHCI_HCD_ISO_TD));

    for (ix = 0; ix < EhciEndpoint->MaxTDs; ix++)
    {
        TD = EHCI_GetIsoTD(EhciEndpoint, ix);
        TD->PhysicalAddress = EhciEndpoint->DmaBufferPA + ix * sizeof(EHCI_HCD_ISO_TD);
    }

    EhciEndpoint->IsoHead = 0;
    EhciEndpoint->IsoDone = 0;
    EhciEndpoint->IsoTail = 0;
    EhciEndpoint->EndpointState = USBPORT_ENDPOINT_PAUSED;

    return MP_STATUS_SUCCESS;
}

static
VOID
EHCI_FillSplitTD(IN PEHCI_ENDPOINT EhciEndpoint,
                 IN PEHCI_HCD_ISO_TD TD,
                 IN PUSBPORT_ISO_BLOCK IsoBlock,
                 IN BOOLEAN IsLast)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &EhciEndpoint->EndpointProperties;
    PUSBPORT_ISO_BLOCK_PACKET Packet = &IsoBlock->Packets[TD->FirstPacket];
    PEHCI_SPLIT_ISOCHRONOUS_TD HwTD = &TD->HwSplitTD;
    BOOLEAN IsInput = Properties->Direction != USBPORT_TRANSFER_DIRECTION_OUT;
    ULONG Length = min(Packet->Length, Properties->MaxPacketSize);
    ULONG StartSplits;
    ULONG Address;
    ULONG FirstPage;

    ASSERT(TD->PacketCount == 1);
    ASSERT(Properties->InterruptScheduleMask != 0);
    ASSERT(IsInput == (Properties->SplitCompletionMask != 0));

    HwTD->EndpointCharacteristics.AsULONG = 0;
    HwTD->EndpointCharacteristics.DeviceAddress = Properties->DeviceAddress;
    HwTD->EndpointCharacteristics.EndpointNumber = Properties->EndpointAddress;
    HwTD->EndpointCharacteristics.HubAddress = Properties->HubAddr;
    HwTD->EndpointCharacteristics.PortNumber = Properties->TtPortNumber ?
                                               Properties->TtPortNumber :
                                               Properties->PortNumber;
    HwTD->EndpointCharacteristics.Direction = IsInput;

    HwTD->MicroFrameControl.AsULONG = 0;
    HwTD->MicroFrameControl.StartMask = Properties->InterruptScheduleMask;
    HwTD->MicroFrameControl.CompletionMask = Properties->SplitCompletionMask;

    HwTD->TransferState.AsULONG = 0;
    HwTD->TransferState.TotalBytes = Length;
    HwTD->TransferState.InterruptOnComplete = IsLast;
    HwTD->TransferState.Status = EHCI_TOKEN_STATUS_ACTIVE;

    Address = Length ? EHCI_GetIsoAddress(IsoBlock->SgList, Packet->Offset) : EhciEndpoint->DmaBufferPA;
    FirstPage = PAGE_SIZE - (Address & (PAGE_SIZE - 1));

    HwTD->Buffer[0].AsULONG = Address;
    HwTD->Buffer[1].AsULONG = 0;

    if (Length > FirstPage)
        HwTD->Buffer[1].AsULONG = EHCI_GetIsoAddress(IsoBlock->SgList, Packet->Offset + FirstPage);

    ASSERT((HwTD->Buffer[1].AsULONG & (PAGE_SIZE - 1)) == 0);

    if (!IsInput)
    {
        StartSplits = max(1, (Length + EHCI_SPLIT_DATA_BYTES - 1) / EHCI_SPLIT_DATA_BYTES);
        ASSERT(StartSplits <= EHCI_MAX_START_SPLITS);

        HwTD->Buffer[1].TransactionCount = StartSplits;
        HwTD->Buffer[1].TransactionPosition = StartSplits == 1 ? EHCI_SPLIT_POSITION_ALL :
                                                                 EHCI_SPLIT_POSITION_BEGIN;
    }

    HwTD->BackPointer = TERMINATE_POINTER;
    HwTD->ExtendedBuffer[0] = 0;
    HwTD->ExtendedBuffer[1] = 0;
}

static
BOOLEAN
EHCI_FillHighSpeedTD(IN PEHCI_ENDPOINT EhciEndpoint,
                     IN PEHCI_HCD_ISO_TD TD,
                     IN PUSBPORT_ISO_BLOCK IsoBlock,
                     IN BOOLEAN IsLast)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &EhciEndpoint->EndpointProperties;
    PEHCI_ISOCHRONOUS_TD HwTD = &TD->HwTD;
    PUSBPORT_ISO_BLOCK_PACKET Packet;
    EHCI_TRANSACTION_CONTROL Transaction;
    ULONG Pages[RTL_NUMBER_OF(HwTD->Buffer)];
    ULONG PageCount = 0;
    ULONG Microframe = EHCI_GetIsoFirstMicroframe(EhciEndpoint);
    ULONG Length;
    ULONG Address;
    ULONG Done;
    ULONG ix;

    RtlZeroMemory(Pages, sizeof(Pages));
    RtlZeroMemory(HwTD->Transaction, sizeof(HwTD->Transaction));

    for (ix = 0; ix < TD->PacketCount; ix++, Microframe += Properties->Period)
    {
        ASSERT(Microframe < EHCI_MICROFRAMES);

        Packet = &IsoBlock->Packets[TD->FirstPacket + ix];
        Length = min(Packet->Length, Properties->TotalMaxPacketSize);

        Address = Length ? EHCI_GetIsoAddress(IsoBlock->SgList, Packet->Offset) : EhciEndpoint->DmaBufferPA;

        if (PageCount == 0 || Pages[PageCount - 1] != (Address & ~(PAGE_SIZE - 1)))
        {
            if (PageCount == RTL_NUMBER_OF(Pages))
                return FALSE;

            Pages[PageCount++] = Address & ~(PAGE_SIZE - 1);
        }

        Transaction.AsULONG = 0;
        Transaction.xOffset = Address & (PAGE_SIZE - 1);
        Transaction.PageSelect = PageCount - 1;
        Transaction.xLength = Length;
        Transaction.InterruptOnComplete = IsLast && ix == TD->PacketCount - 1;
        Transaction.Status = EHCI_ISO_STATUS_ACTIVE;

        /* The controller goes on in the next page pointer when a packet crosses a page */
        for (Done = PAGE_SIZE - Transaction.xOffset; Done < Length; Done += PAGE_SIZE)
        {
            if (PageCount == RTL_NUMBER_OF(Pages))
                return FALSE;

            Pages[PageCount++] = EHCI_GetIsoAddress(IsoBlock->SgList, Packet->Offset + Done);
            ASSERT((Pages[PageCount - 1] & (PAGE_SIZE - 1)) == 0);
        }

        HwTD->Transaction[Microframe] = Transaction;
    }

    for (ix = 0; ix < RTL_NUMBER_OF(Pages); ix++)
    {
        HwTD->Buffer[ix].AsULONG = Pages[ix];
        HwTD->ExtendedBuffer[ix] = 0;
    }

    ASSERT(Properties->MaxPacketSize <= 1024);
    ASSERT(Properties->TransactionPerMicroframe >= 1);
    ASSERT(Properties->TransactionPerMicroframe <= 3);

    HwTD->Buffer[0].DeviceAddress = Properties->DeviceAddress;
    HwTD->Buffer[0].EndpointNumber = Properties->EndpointAddress;
    HwTD->Buffer[1].MaximumPacketSize = Properties->MaxPacketSize;
    HwTD->Buffer[1].Direction = Properties->Direction != USBPORT_TRANSFER_DIRECTION_OUT;
    HwTD->Buffer[2].Multi = Properties->TransactionPerMicroframe;

    return TRUE;
}

MPSTATUS
NTAPI
EHCI_SubmitIsoTransfer(IN PVOID ehciExtension,
                       IN PVOID ehciEndpoint,
                       IN PUSBPORT_TRANSFER_PARAMETERS TransferParameters,
                       IN PVOID ehciTransfer,
                       IN PUSBPORT_ISO_BLOCK IsoBlock)
{
    PEHCI_EXTENSION EhciExtension = ehciExtension;
    PEHCI_ENDPOINT EhciEndpoint = ehciEndpoint;
    PEHCI_TRANSFER EhciTransfer = ehciTransfer;
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &EhciEndpoint->EndpointProperties;
    PEHCI_HCD_ISO_TD TD;
    ULONG PacketsPerTD = EHCI_GetIsoPacketsPerTD(EhciEndpoint);
    ULONG FramesPerTD = EHCI_GetIsoFramesPerTD(EhciEndpoint);
    ULONG CountTDs;
    ULONG CurrentFrame;
    ULONG StartFrame;
    ULONG NextFrame;
    ULONG ix;
    BOOLEAN IsQueued;
    BOOLEAN IsLast;

    ASSERT(Properties->TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS);
    ASSERT(IsoBlock->NumberOfPackets != 0);

    CountTDs = (IsoBlock->NumberOfPackets + PacketsPerTD - 1) / PacketsPerTD;

    if (CountTDs > EhciEndpoint->MaxTDs)
    {
        DPRINT1("EHCI_SubmitIsoTransfer: %lu packets are too many\n", IsoBlock->NumberOfPackets);
        return MP_STATUS_FAILURE;
    }

    if (Properties->Direction == USBPORT_TRANSFER_DIRECTION_OUT)
    {
        for (ix = 0; ix < IsoBlock->NumberOfPackets; ix++)
        {
            if (IsoBlock->Packets[ix].Length > Properties->TotalMaxPacketSize)
            {
                DPRINT1("EHCI_SubmitIsoTransfer: packet %lu has %lu bytes\n", ix, IsoBlock->Packets[ix].Length);
                return MP_STATUS_FAILURE;
            }
        }
    }

    CurrentFrame = EHCI_Get32BitFrameNumber(EhciExtension);
    EHCI_ReclaimIsoTDs(EhciEndpoint, CurrentFrame);

    IsQueued = EhciEndpoint->IsoDone != EhciEndpoint->IsoTail;

    if (CountTDs > EhciEndpoint->MaxTDs - (EhciEndpoint->IsoTail - EhciEndpoint->IsoHead))
        return IsQueued ? MP_STATUS_NO_RESOURCES : MP_STATUS_BUSY;

    RtlZeroMemory(EhciTransfer, sizeof(EHCI_TRANSFER));

    EhciTransfer->TransferParameters = TransferParameters;
    EhciTransfer->USBDStatus = USBD_STATUS_SUCCESS;
    EhciTransfer->EhciEndpoint = EhciEndpoint;
    EhciTransfer->IsoBlock = IsoBlock;
    EhciTransfer->PendingTDs = CountTDs;

    for (ix = 0; ix < CountTDs; ix++)
    {
        TD = EHCI_GetIsoTD(EhciEndpoint, EhciEndpoint->IsoTail + ix);
        ASSERT(!(TD->TdFlags & EHCI_ISO_TD_FLAG_IN_SCHEDULE));

        TD->EhciTransfer = EhciTransfer;
        TD->FirstPacket = ix * PacketsPerTD;
        TD->PacketCount = min(PacketsPerTD, IsoBlock->NumberOfPackets - TD->FirstPacket);
        IsLast = ix == CountTDs - 1;

        if (Properties->DeviceSpeed != UsbHighSpeed)
        {
            EHCI_FillSplitTD(EhciEndpoint, TD, IsoBlock, IsLast);
        }
        else if (!EHCI_FillHighSpeedTD(EhciEndpoint, TD, IsoBlock, IsLast))
        {
            DPRINT1("EHCI_SubmitIsoTransfer: the packets of one frame are too far apart\n");
            return MP_STATUS_FAILURE;
        }
    }

    CurrentFrame = EHCI_Get32BitFrameNumber(EhciExtension);

    if (IsoBlock->TransferFlags & USBD_START_ISO_TRANSFER_ASAP)
    {
        StartFrame = CurrentFrame + EHCI_ISO_SCHEDULE_DELAY;

        for (ix = EhciEndpoint->IsoTail; ix != EhciEndpoint->IsoDone; ix--)
        {
            TD = EHCI_GetIsoTD(EhciEndpoint, ix - 1);

            if (!TD->EhciTransfer)
                continue;

            NextFrame = TD->Frame + FramesPerTD;

            if (!EHCI_IsFrameOver(NextFrame, StartFrame))
                StartFrame = NextFrame;

            break;
        }

        while (StartFrame % FramesPerTD != Properties->ScheduleOffset % FramesPerTD)
            StartFrame++;
    }
    else
    {
        StartFrame = IsoBlock->StartFrame;
    }

    if (EHCI_IsFrameOver(StartFrame, CurrentFrame + EHCI_ISO_SCHEDULE_DELAY))
    {
        DPRINT1("EHCI_SubmitIsoTransfer: start frame %lx is out of reach at %lx\n", StartFrame, CurrentFrame);
        return MP_STATUS_FAILURE;
    }

    if (StartFrame + CountTDs * FramesPerTD - CurrentFrame >= EHCI_FRAME_LIST_MAX_ENTRIES)
        return IsQueued ? MP_STATUS_NO_RESOURCES : MP_STATUS_FAILURE;

    IsoBlock->StartFrame = StartFrame;

    for (ix = 0; ix < CountTDs; ix++)
    {
        TD = EHCI_GetIsoTD(EhciEndpoint, EhciEndpoint->IsoTail + ix);
        TD->Frame = StartFrame + ix * FramesPerTD;
        EHCI_LinkIsoTD(EhciExtension, EhciEndpoint, TD);
    }

    EhciEndpoint->IsoTail += CountTDs;
    ASSERT(EhciEndpoint->IsoTail - EhciEndpoint->IsoHead <= EhciEndpoint->MaxTDs);

    EHCI_EnablePeriodicList(EhciExtension);

    return MP_STATUS_SUCCESS;
}

VOID
NTAPI
EHCI_AbortIsoTransfer(IN PEHCI_EXTENSION EhciExtension,
                      IN PEHCI_ENDPOINT EhciEndpoint,
                      IN PEHCI_TRANSFER EhciTransfer)
{
    PEHCI_HCD_ISO_TD TD;
    ULONG ix;

    for (ix = EhciEndpoint->IsoDone; ix != EhciEndpoint->IsoTail; ix++)
    {
        TD = EHCI_GetIsoTD(EhciEndpoint, ix);

        if (TD->EhciTransfer != EhciTransfer)
            continue;

        EHCI_UnlinkIsoTD(EhciExtension, TD);
        TD->EhciTransfer = NULL;

        ASSERT(EhciTransfer->PendingTDs != 0);
        EhciTransfer->PendingTDs--;
    }

    ASSERT(EhciTransfer->PendingTDs == 0);
}

VOID
NTAPI
EHCI_SetIsoEndpointState(IN PEHCI_EXTENSION EhciExtension,
                         IN PEHCI_ENDPOINT EhciEndpoint,
                         IN ULONG EndpointState)
{
    PEHCI_HCD_ISO_TD TD;
    ULONG FirstFrame;
    ULONG ix;

    DPRINT("EHCI_SetIsoEndpointState: EhciEndpoint - %p, EndpointState - %x\n",
           EhciEndpoint,
           EndpointState);

    ASSERT(EndpointState == USBPORT_ENDPOINT_ACTIVE ||
           EndpointState == USBPORT_ENDPOINT_PAUSED ||
           EndpointState == USBPORT_ENDPOINT_REMOVE);

    FirstFrame = EHCI_Get32BitFrameNumber(EhciExtension) + EHCI_ISO_SCHEDULE_DELAY;

    for (ix = EhciEndpoint->IsoDone; ix != EhciEndpoint->IsoTail; ix++)
    {
        TD = EHCI_GetIsoTD(EhciEndpoint, ix);

        if (EndpointState != USBPORT_ENDPOINT_ACTIVE)
        {
            EHCI_UnlinkIsoTD(EhciExtension, TD);
        }
        else if (TD->EhciTransfer &&
                 !(TD->TdFlags & EHCI_ISO_TD_FLAG_IN_SCHEDULE) &&
                 !EHCI_IsFrameOver(TD->Frame, FirstFrame))
        {
            EHCI_LinkIsoTD(EhciExtension, EhciEndpoint, TD);
        }
    }

    EhciEndpoint->RequestedState = EndpointState;
    EhciEndpoint->EndpointState = EndpointState;
}

static
BOOLEAN
EHCI_IsIsoTDActive(IN PEHCI_ENDPOINT EhciEndpoint,
                   IN PEHCI_HCD_ISO_TD TD)
{
    EHCI_TRANSACTION_CONTROL Transaction;
    EHCI_SPLIT_TRANSFER_STATE State;
    ULONG ix;

    if (EhciEndpoint->EndpointProperties.DeviceSpeed != UsbHighSpeed)
    {
        State.AsULONG = *(volatile ULONG *)&TD->HwSplitTD.TransferState.AsULONG;
        return (State.Status & EHCI_TOKEN_STATUS_ACTIVE) != 0;
    }

    for (ix = 0; ix < RTL_NUMBER_OF(TD->HwTD.Transaction); ix++)
    {
        Transaction.AsULONG = *(volatile ULONG *)&TD->HwTD.Transaction[ix].AsULONG;

        if (Transaction.Status & EHCI_ISO_STATUS_ACTIVE)
            return TRUE;
    }

    return FALSE;
}

static
VOID
EHCI_CompleteSplitPacket(IN PEHCI_ENDPOINT EhciEndpoint,
                         IN PEHCI_HCD_ISO_TD TD,
                         IN OUT PUSBPORT_ISO_BLOCK_PACKET Packet)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &EhciEndpoint->EndpointProperties;
    EHCI_SPLIT_TRANSFER_STATE State = TD->HwSplitTD.TransferState;
    ULONG Length = min(Packet->Length, Properties->MaxPacketSize);

    if (State.Status & EHCI_TOKEN_STATUS_ACTIVE)
        return;

    if (State.Status & EHCI_TOKEN_STATUS_BABBLE_DETECTED)
    {
        Packet->Status = USBD_STATUS_BABBLE_DETECTED;
    }
    else if (State.Status & EHCI_TOKEN_STATUS_DATA_BUFFER_ERROR)
    {
        Packet->Status = USBD_STATUS_DATA_BUFFER_ERROR;
    }
    else if (State.Status & (EHCI_TOKEN_STATUS_HALTED |
                             EHCI_TOKEN_STATUS_TRANSACTION_ERROR |
                             EHCI_TOKEN_STATUS_MISSED_MICROFRAME))
    {
        Packet->Status = USBD_STATUS_XACT_ERROR;
    }
    else
    {
        Packet->Status = USBD_STATUS_SUCCESS;
        Packet->ActualLength = Length;

        if (Properties->Direction != USBPORT_TRANSFER_DIRECTION_OUT)
            Packet->ActualLength -= min(State.TotalBytes, Length);
    }
}

static
VOID
EHCI_CompleteHighSpeedPacket(IN PEHCI_ENDPOINT EhciEndpoint,
                             IN EHCI_TRANSACTION_CONTROL Transaction,
                             IN OUT PUSBPORT_ISO_BLOCK_PACKET Packet)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &EhciEndpoint->EndpointProperties;
    ULONG Length = min(Packet->Length, Properties->TotalMaxPacketSize);

    if (Transaction.Status & EHCI_ISO_STATUS_ACTIVE)
        return;

    if (Transaction.Status & EHCI_ISO_STATUS_BABBLE_DETECTED)
    {
        Packet->Status = USBD_STATUS_BABBLE_DETECTED;
    }
    else if (Transaction.Status & EHCI_ISO_STATUS_DATA_BUFFER_ERROR)
    {
        Packet->Status = USBD_STATUS_DATA_BUFFER_ERROR;
    }
    else if (Transaction.Status & EHCI_ISO_STATUS_TRANSACTION_ERROR)
    {
        Packet->Status = USBD_STATUS_XACT_ERROR;
    }
    else
    {
        Packet->Status = USBD_STATUS_SUCCESS;
        Packet->ActualLength = Length;

        if (Properties->Direction != USBPORT_TRANSFER_DIRECTION_OUT)
            Packet->ActualLength = min(Transaction.xLength, Length);
    }
}

static
VOID
EHCI_ProcessDoneIsoTD(IN PEHCI_EXTENSION EhciExtension,
                      IN PEHCI_ENDPOINT EhciEndpoint,
                      IN PEHCI_HCD_ISO_TD TD)
{
    PEHCI_TRANSFER EhciTransfer = TD->EhciTransfer;
    PUSBPORT_ISO_BLOCK_PACKET Packet;
    ULONG Microframe = 0;
    ULONG ix;

    ASSERT(EhciTransfer->EhciEndpoint == EhciEndpoint);
    ASSERT(EhciTransfer->PendingTDs != 0);
    ASSERT(TD->FirstPacket + TD->PacketCount <= EhciTransfer->IsoBlock->NumberOfPackets);

    EHCI_UnlinkIsoTD(EhciExtension, TD);

    if (EhciEndpoint->EndpointProperties.DeviceSpeed == UsbHighSpeed)
        Microframe = EHCI_GetIsoFirstMicroframe(EhciEndpoint);

    for (ix = 0; ix < TD->PacketCount; ix++)
    {
        Packet = &EhciTransfer->IsoBlock->Packets[TD->FirstPacket + ix];
        ASSERT(Packet->ActualLength == 0);

        if (EhciEndpoint->EndpointProperties.DeviceSpeed == UsbHighSpeed)
        {
            EHCI_CompleteHighSpeedPacket(EhciEndpoint,
                                         TD->HwTD.Transaction[Microframe],
                                         Packet);
            Microframe += EhciEndpoint->EndpointProperties.Period;
        }
        else
        {
            EHCI_CompleteSplitPacket(EhciEndpoint, TD, Packet);
        }

        EhciTransfer->TransferLen += Packet->ActualLength;
    }

    TD->EhciTransfer = NULL;

    if (--EhciTransfer->PendingTDs == 0)
    {
        RegPacket.UsbPortCompleteIsoTransfer(EhciExtension,
                                             EhciEndpoint,
                                             EhciTransfer->TransferParameters,
                                             EhciTransfer->TransferLen);
    }
}

VOID
NTAPI
EHCI_PollIsoEndpoint(IN PEHCI_EXTENSION EhciExtension,
                     IN PEHCI_ENDPOINT EhciEndpoint)
{
    PEHCI_HCD_ISO_TD TD;
    ULONG CurrentFrame;

    if (EhciEndpoint->IsoDone == EhciEndpoint->IsoTail)
        return;

    CurrentFrame = EHCI_Get32BitFrameNumber(EhciExtension);

    while (EhciEndpoint->IsoDone != EhciEndpoint->IsoTail)
    {
        TD = EHCI_GetIsoTD(EhciEndpoint, EhciEndpoint->IsoDone);

        if (TD->EhciTransfer)
        {
            /* The status of the last microframe can come after the frame number */
            if (EHCI_IsIsoTDActive(EhciEndpoint, TD) &&
                !EHCI_IsFrameOver(TD->Frame, CurrentFrame - 1))
            {
                break;
            }

            EHCI_ProcessDoneIsoTD(EhciExtension, EhciEndpoint, TD);
        }

        EhciEndpoint->IsoDone++;
    }
}
