/*
 * PROJECT:     LiberNT driver for USB 2.0 host controllers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Isochronous transfers, at high speed and through a transaction translator
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ehci.h"

/* Every frame with packets takes a slot, or more at high speed. The numbers of the slots only count up */
#define SLOTS 256

/* An interrupt comes with the end of a transfer, and with one of so many slots: then there is room for new ones */
#define INTERRUPT_DISTANCE 64

/* The controller can write to the slots of a frame, and to their data, until the next frame is over as well */
#define FRAMES_TO_WAIT 2

/* The packets of a request at most, and their bytes */
#define LONGEST_FULL_SPEED (255 * 1023)
#define LONGEST_HIGH_SPEED (1024 * 3 * 1024)

C_ASSERT(!(SLOTS & (SLOTS - 1)));
C_ASSERT(INTERRUPT_DISTANCE < SLOTS);

static PEHCI_ISO_SLOT IsoSlot(PEHCI_PIPE Pipe, ULONG Number)
{
    return &Pipe->Iso.Slots[Number % SLOTS];
}

static BOOLEAN IsFast(PEHCI_PIPE Pipe)
{
    return Pipe->Iso.Properties.DeviceSpeed == UsbHighSpeed;
}

static BOOLEAN IsFrameOver(PEHCI_ISO_SLOT Slot, ULONG Now)
{
    return (LONG)(Now - Slot->Frame) >= FRAMES_TO_WAIT;
}

/* The microframes from one packet to the next. USB 2.0, 9.6.6: bInterval is an exponent. It can be longer than the period, for which the
   port driver has booked the time */
static ULONG IntervalOf(PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    if (Properties->DeviceSpeed != UsbHighSpeed)
        return MICROFRAMES;
    return 1u << (min(max(Properties->Reserved4, 1), 16) - 1);
}

static ULONG PacketsPerFrame(PEHCI_PIPE Pipe)
{
    return max(MICROFRAMES / IntervalOf(&Pipe->Iso.Properties), 1);
}

/* Within the frames of an interval the packet is in the one that the port driver has booked */
static ULONG FrameOfPacket(PEHCI_PIPE Pipe, PUSBPORT_ISO_BLOCK Block, ULONG Packet)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Pipe->Iso.Properties;
    ULONG Frames, Delay;

    if (!IsFast(Pipe) || Properties->Period <= MICROFRAMES)
        return Block->StartFrame + Packet / PacketsPerFrame(Pipe);

    Frames = Properties->Period / MICROFRAMES;
    Delay = (Properties->ScheduleOffset - Block->StartFrame) & (Frames - 1);
    return Block->StartFrame + Delay + Packet * (IntervalOf(Properties) / MICROFRAMES);
}

/* The place that the port driver has found for the endpoint */
static BOOLEAN IsPlaceGood(PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    const ULONG Period = Properties->Period;
    ULONG Microframe;

    if (!BitScanForward(&Microframe, Properties->InterruptScheduleMask))
        return FALSE;

    if (Properties->DeviceSpeed == UsbHighSpeed)
    {
        return Period && !(Period & (Period - 1)) && Period <= IntervalOf(Properties) && Microframe < Period &&
               Properties->ScheduleOffset < max(Period / MICROFRAMES, 1) && Properties->MaxPacketSize <= 1024 &&
               Properties->TransactionPerMicroframe >= 1 && Properties->TransactionPerMicroframe <= 3;
    }
    return Properties->DeviceSpeed == UsbFullSpeed && Period == 1 && Properties->TotalMaxPacketSize <= 1023 &&
           (Properties->Direction == USBPORT_TRANSFER_DIRECTION_OUT || Properties->SplitCompletionMask);
}

VOID EhciQueryIsoRequirements(PUSBPORT_ENDPOINT_PROPERTIES Properties, PUSBPORT_ENDPOINT_REQUIREMENTS Requirements)
{
    Requirements->HeaderBufferSize = SLOTS * sizeof(EHCI_ISO_SLOT);
    Requirements->MaxTransferSize = Properties->DeviceSpeed == UsbHighSpeed ? LONGEST_HIGH_SPEED : LONGEST_FULL_SPEED;
}

MPSTATUS EhciOpenIso(PEHCI_PIPE Pipe, PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    ULONG i;

    if (!IsPlaceGood(Properties))
        return MP_STATUS_FAILURE;
    if (!Properties->BufferVA || Properties->BufferLength < SLOTS * sizeof(EHCI_ISO_SLOT))
        return MP_STATUS_NO_RESOURCES;

    RtlZeroMemory(Pipe, sizeof(*Pipe));
    RtlZeroMemory((PVOID)Properties->BufferVA, SLOTS * sizeof(EHCI_ISO_SLOT));
    InitializeListHead(&Pipe->Jobs);
    Pipe->Type = USBPORT_TRANSFER_TYPE_ISOCHRONOUS;
    Pipe->IsIn = Properties->Direction != USBPORT_TRANSFER_DIRECTION_OUT;
    Pipe->Iso.Properties = *Properties;
    Pipe->Iso.Slots = (PEHCI_ISO_SLOT)Properties->BufferVA;
    for (i = 0; i < SLOTS; i++)
        Pipe->Iso.Slots[i].Address = Properties->BufferPA + i * sizeof(EHCI_ISO_SLOT);
    return MP_STATUS_SUCCESS;
}

static ULONG SplitSchedule(PEHCI_PIPE Pipe)
{
    return Pipe->Iso.Properties.InterruptScheduleMask | QH_COMPLETION_MASK((ULONG)Pipe->Iso.Properties.SplitCompletionMask);
}

/* Another endpoint needs the microframes that the packets have had. The controller can be at those of the next frame */
MPSTATUS EhciChangeIso(PEHCI_HOST Host, PEHCI_PIPE Pipe, PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    ULONG Now, Number;

    if (!IsPlaceGood(Properties))
        return MP_STATUS_FAILURE;
    Pipe->Iso.Properties = *Properties;
    if (IsFast(Pipe) || Pipe->Place != EhciScheduled)
        return MP_STATUS_SUCCESS;

    Now = EhciGetFrameNumber(Host);
    for (Number = Pipe->Iso.FirstPending; Number != Pipe->Iso.NextFree; Number++)
    {
        PEHCI_ISO_SLOT Slot = IsoSlot(Pipe, Number);

        if (Slot->IsLinked && (LONG)(Slot->Frame - Now) > 1)
            Slot->Split.Schedule = SplitSchedule(Pipe);
    }
    return MP_STATUS_SUCCESS;
}

/* EHCI 4.7.2.1: the isochronous descriptors of a frame come before its queue heads */
volatile ULONG *EhciFindQueueLink(PEHCI_HOST Host, ULONG Index)
{
    volatile ULONG *Link = &Host->FrameList[Index];
    PEHCI_ISO_SLOT Slot;

    for (Slot = Host->IsoFrames[Index]; Slot; Slot = Slot->Next)
        Link = &Slot->Link;
    return Link;
}

static VOID LinkSlot(PEHCI_HOST Host, PEHCI_ISO_SLOT Slot, ULONG Kind)
{
    const ULONG Index = Slot->Frame % FRAME_LIST_LENGTH;

    Slot->Next = Host->IsoFrames[Index];
    Slot->Link = Host->FrameList[Index];
    Slot->IsLinked = TRUE;
    Host->IsoFrames[Index] = Slot;
    EhciSetLink(&Host->FrameList[Index], Slot->Address | Kind);
}

/* The link of the slot itself stays for a controller that is at it */
static VOID UnlinkSlot(PEHCI_HOST Host, PEHCI_ISO_SLOT Slot)
{
    const ULONG Index = Slot->Frame % FRAME_LIST_LENGTH;
    volatile ULONG *Link = &Host->FrameList[Index];
    PEHCI_ISO_SLOT *Place = &Host->IsoFrames[Index];

    if (!Slot->IsLinked)
        return;
    while (*Place != Slot)
    {
        Link = &(*Place)->Link;
        Place = &(*Place)->Next;
    }
    *Place = Slot->Next;
    EhciSetLink(Link, Slot->Link);
    Slot->IsLinked = FALSE;
}

VOID EhciEnterIso(PEHCI_HOST Host, PEHCI_PIPE Pipe)
{
    if (Pipe->Place == EhciScheduled)
        return;

    /* The frame number can have begun anew, and nobody waits for what the slots had */
    if (IsListEmpty(&Pipe->Jobs))
        Pipe->Iso.FirstUsed = Pipe->Iso.FirstPending = Pipe->Iso.NextFree;
    InsertTailList(&Host->IsoPipes, &Pipe->Link);
    Pipe->Place = EhciScheduled;
    Host->FramePipes++;
    EhciUseSchedule(Host, USBCMD_PSE);
}

VOID EhciLeaveIso(PEHCI_HOST Host, PEHCI_PIPE Pipe)
{
    ULONG Number;

    if (Pipe->Place != EhciScheduled)
        return;
    for (Number = Pipe->Iso.FirstPending; Number != Pipe->Iso.NextFree; Number++)
        UnlinkSlot(Host, IsoSlot(Pipe, Number));
    RemoveEntryList(&Pipe->Link);
    Pipe->Place = EhciOutside;
    Host->FramePipes--;
}

/* The controller stands for good, and the frame list can be gone */
VOID EhciEmptyIso(PEHCI_HOST Host)
{
    PEHCI_ISO_SLOT Slot;
    ULONG i;

    for (i = 0; i < FRAME_LIST_LENGTH; i++)
    {
        for (Slot = Host->IsoFrames[i]; Slot; Slot = Slot->Next)
            Slot->IsLinked = FALSE;
        Host->IsoFrames[i] = NULL;
    }
    while (!IsListEmpty(&Host->IsoPipes))
        CONTAINING_RECORD(RemoveHeadList(&Host->IsoPipes), EHCI_PIPE, Link)->Place = EhciOutside;
}

/* The packets have their data in ascending order, so the search goes on where the last one has ended */
static BOOLEAN FindData(PUSBPORT_SCATTER_GATHER_LIST List, ULONG Offset, PULONG Index, PULONG Address)
{
    for (; *Index < List->SgElementCount; (*Index)++)
    {
        const USBPORT_SCATTER_GATHER_ELEMENT *Element = &List->SgElement[*Index];

        if (Offset - Element->SgOffset < Element->SgTransferLength)
        {
            *Address = Element->SgPhysicalAddress.LowPart + (Offset - Element->SgOffset);
            return !Element->SgPhysicalAddress.HighPart;
        }
    }
    return FALSE;
}

/* A packet has its data in one page or in two. NextPage is 0 when there is one */
static BOOLEAN MapPacket(PEHCI_ISO_JOB Job, PUSBPORT_ISO_BLOCK_PACKET Packet, PEHCI_ISO_SLOT Slot, PULONG Index, PULONG Address, PULONG NextPage)
{
    PUSBPORT_SCATTER_GATHER_LIST List = Job->Block->SgList;
    ULONG InFirst;

    *NextPage = 0;

    /* Nothing is read or written there, but the address has to be a valid one */
    if (!Packet->Length)
    {
        *Address = Slot->Address - Slot->Address % EHCI_PAGE;
        return TRUE;
    }

    if (!FindData(List, Packet->Offset, Index, Address))
        return FALSE;
    InFirst = EHCI_PAGE - *Address % EHCI_PAGE;
    if (Packet->Length <= InFirst)
        return TRUE;
    return FindData(List, Packet->Offset + InFirst, Index, NextPage) && !(*NextPage % EHCI_PAGE);
}

/* EHCI 3.3: the transactions of a frame share seven pages, and each one names the page that it starts in. Takes the packets from NextPacket
   on, as many as the frame has and the pages suffice for */
static VOID FillFastSlot(PEHCI_PIPE Pipe, PEHCI_ISO_JOB Job, PEHCI_ISO_SLOT Slot)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Pipe->Iso.Properties;
    const ULONG PerFrame = PacketsPerFrame(Pipe), Interval = IntervalOf(Properties);
    EHCI_ITD Descriptor = { 0 };
    ULONG Pages = 0, Microframe;

    BitScanForward(&Microframe, Properties->InterruptScheduleMask);
    Microframe += Job->NextPacket % PerFrame * Interval;
    Slot->FirstMicroframe = (UCHAR)Microframe;

    do
    {
        PUSBPORT_ISO_BLOCK_PACKET Packet = &Job->Block->Packets[Job->NextPacket];
        ULONG Index = Job->Element, Address, NextPage, Page;

        if (MapPacket(Job, Packet, Slot, &Index, &Address, &NextPage))
        {
            const ULONG InPage = Address % EHCI_PAGE;

            Page = Pages && Descriptor.Page[Pages - 1] == Address - InPage ? Pages - 1 : Pages;

            /* The rest of the frame goes into another slot */
            if (Page + (NextPage ? 2 : 1) > ITD_PAGES)
                break;
            Descriptor.Page[Page] = Address - InPage;
            Pages = Page + 1;
            if (NextPage)
                Descriptor.Page[Pages++] = NextPage;
            Descriptor.Transaction[Microframe] = ITD_ACTIVE | ITD_BYTES(Packet->Length) | ITD_PAGE(Page) | InPage;
            Job->Element = Index;
        }
        else
        {
            Packet->Status = USBD_STATUS_DATA_BUFFER_ERROR;
        }
        Slot->PacketCount++;
        Job->NextPacket++;
        Microframe += Interval;
    } while (Job->NextPacket != Job->Block->NumberOfPackets && Job->NextPacket % PerFrame);

    Descriptor.Page[0] |= Properties->DeviceAddress | QH_ENDPOINT(Properties->EndpointAddress & 15u);
    Descriptor.Page[1] |= Properties->MaxPacketSize | (Pipe->IsIn ? ITD_IN : 0);
    Descriptor.Page[2] |= Properties->TransactionPerMicroframe;
    Slot->Fast = Descriptor;
}

static VOID FillSplitSlot(PEHCI_PIPE Pipe, PEHCI_ISO_JOB Job, PEHCI_ISO_SLOT Slot)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Pipe->Iso.Properties;
    PUSBPORT_ISO_BLOCK_PACKET Packet = &Job->Block->Packets[Job->NextPacket];
    EHCI_SITD Descriptor = { .Back = LINK_END, .Schedule = SplitSchedule(Pipe) };
    ULONG Address, NextPage, Starts;

    Descriptor.Endpoint = Properties->DeviceAddress | QH_ENDPOINT(Properties->EndpointAddress & 15u) |
                          SITD_PORT((ULONG)Properties->TtPortNumber) | (Pipe->IsIn ? SITD_IN : 0);
    if (Properties->HubAddr != EHCI_NO_HUB)
        Descriptor.Endpoint |= QH_HUB((ULONG)Properties->HubAddr);

    if (MapPacket(Job, Packet, Slot, &Job->Element, &Address, &NextPage))
    {
        Descriptor.Page[0] = Address;
        Descriptor.Page[1] = NextPage ? NextPage : Address - Address % EHCI_PAGE;
        Descriptor.Token = SITD_ACTIVE | SITD_BYTES(Packet->Length);

        /* EHCI 3.4.4: a packet that goes out in more than one part begins with the first one */
        if (!Pipe->IsIn)
        {
            Starts = max((Packet->Length + SITD_START_BYTES - 1) / SITD_START_BYTES, 1);
            Descriptor.Page[1] |= Starts | (Starts > 1 ? SITD_BEGIN : 0);
        }
    }
    else
    {
        Packet->Status = USBD_STATUS_DATA_BUFFER_ERROR;
    }
    Slot->Split = Descriptor;
    Slot->PacketCount = 1;
    Job->NextPacket++;
}

/* The interrupt comes with the last packet of the slot */
static VOID WantInterrupt(PEHCI_PIPE Pipe, PEHCI_ISO_SLOT Slot)
{
    if (IsFast(Pipe))
        Slot->Fast.Transaction[Slot->FirstMicroframe + (Slot->PacketCount - 1) * IntervalOf(&Pipe->Iso.Properties)] |= ITD_IOC;
    else
        Slot->Split.Token |= SITD_IOC;
}

static VOID AddIsoSlot(PEHCI_HOST Host, PEHCI_PIPE Pipe, PEHCI_ISO_JOB Job, ULONG Frame)
{
    PEHCI_ISO_SLOT Slot = IsoSlot(Pipe, Pipe->Iso.NextFree);

    Slot->Job = Job;
    Slot->Frame = Frame;
    Slot->FirstPacket = (USHORT)Job->NextPacket;
    Slot->PacketCount = 0;
    Slot->FirstMicroframe = 0;
    if (IsFast(Pipe))
        FillFastSlot(Pipe, Job, Slot);
    else
        FillSplitSlot(Pipe, Job, Slot);
    Job->PendingSlots++;
    Pipe->Iso.NextFree++;

    if (Job->NextPacket == Job->Block->NumberOfPackets || !(Pipe->Iso.NextFree % INTERRUPT_DISTANCE))
        WantInterrupt(Pipe, Slot);
    LinkSlot(Host, Slot, IsFast(Pipe) ? LINK_ITD : LINK_SITD);
}

/* A frame that the list has no place for yet has to wait, as well as a packet without a free slot. The packets of a frame that has begun are
   lost, the port driver has given them their status */
static VOID FillFrames(PEHCI_HOST Host, PEHCI_PIPE Pipe, ULONG Now)
{
    PLIST_ENTRY Link;

    for (Link = Pipe->Jobs.Flink; Link != &Pipe->Jobs; Link = Link->Flink)
    {
        PEHCI_ISO_JOB Job = CONTAINING_RECORD(Link, EHCI_ISO_JOB, Link);

        while (Job->NextPacket < Job->Block->NumberOfPackets)
        {
            const ULONG Frame = FrameOfPacket(Pipe, Job->Block, Job->NextPacket);
            const LONG Distance = (LONG)(Frame - Now);

            if (Distance <= 0)
            {
                Job->NextPacket++;
                continue;
            }
            if (Distance >= FRAME_LIST_LENGTH || Pipe->Iso.NextFree - Pipe->Iso.FirstUsed == SLOTS)
                return;
            AddIsoSlot(Host, Pipe, Job, Frame);
        }
    }
}

static BOOLEAN IsSlotActive(PEHCI_PIPE Pipe, PEHCI_ISO_SLOT Slot)
{
    ULONG i;

    if (!IsFast(Pipe))
        return (Slot->Split.Token & SITD_ACTIVE) != 0;
    for (i = 0; i < MICROFRAMES; i++)
    {
        if (Slot->Fast.Transaction[i] & ITD_ACTIVE)
            return TRUE;
    }
    return FALSE;
}

/* FALSE for a packet that the controller has not come to */
static BOOLEAN ReadFastResult(ULONG Transaction, USBD_STATUS *Status, PULONG Received)
{
    *Received = ITD_BYTES_DONE(Transaction);
    *Status = USBD_STATUS_SUCCESS;
    if (Transaction & ITD_BABBLE)
        *Status = USBD_STATUS_BABBLE_DETECTED;
    else if (Transaction & ITD_BUFFER_ERROR)
        *Status = USBD_STATUS_DATA_BUFFER_ERROR;
    else if (Transaction & ITD_XACT_ERROR)
        *Status = USBD_STATUS_XACT_ERROR;
    return !(Transaction & ITD_ACTIVE);
}

static BOOLEAN ReadSplitResult(ULONG Token, ULONG Length, USBD_STATUS *Status, PULONG Received)
{
    *Received = Length - min(SITD_BYTES_LEFT(Token), Length);
    *Status = USBD_STATUS_SUCCESS;
    if (Token & SITD_BABBLE)
        *Status = USBD_STATUS_BABBLE_DETECTED;
    else if (Token & SITD_BUFFER_ERROR)
        *Status = USBD_STATUS_DATA_BUFFER_ERROR;
    else if (Token & SITD_ERRORS)
        *Status = USBD_STATUS_XACT_ERROR;
    return !(Token & SITD_ACTIVE);
}

static VOID TakeResults(PEHCI_PIPE Pipe, PEHCI_ISO_SLOT Slot)
{
    const ULONG Interval = IntervalOf(&Pipe->Iso.Properties);
    PEHCI_ISO_JOB Job = Slot->Job;
    ULONG i, Received;

    for (i = 0; i < Slot->PacketCount; i++)
    {
        PUSBPORT_ISO_BLOCK_PACKET Packet = &Job->Block->Packets[Slot->FirstPacket + i];
        USBD_STATUS Status;
        BOOLEAN IsDone;

        /* One without a valid address has its status already, and no transaction */
        if (Packet->Status == USBD_STATUS_DATA_BUFFER_ERROR)
            continue;
        if (IsFast(Pipe))
            IsDone = ReadFastResult(Slot->Fast.Transaction[Slot->FirstMicroframe + i * Interval], &Status, &Received);
        else
            IsDone = ReadSplitResult(Slot->Split.Token, Packet->Length, &Status, &Received);

        /* The status of the port driver stays */
        if (!IsDone)
            continue;
        Packet->Status = Status;
        if (Status != USBD_STATUS_SUCCESS)
            continue;
        Packet->ActualLength = Pipe->IsIn ? min(Received, Packet->Length) : Packet->Length;
        Job->Transferred += Packet->ActualLength;
    }
    Job->PendingSlots--;
    Slot->Job = NULL;
}

/* A slot gives its results once the controller is through with it. It is used again after its frame is over */
static VOID RetireSlots(PEHCI_HOST Host, PEHCI_PIPE Pipe, ULONG Now)
{
    for (; Pipe->Iso.FirstPending != Pipe->Iso.NextFree; Pipe->Iso.FirstPending++)
    {
        PEHCI_ISO_SLOT Slot = IsoSlot(Pipe, Pipe->Iso.FirstPending);

        /* That of an aborted transfer has nobody to give them to */
        if (!Slot->Job)
            continue;
        if (!IsFrameOver(Slot, Now) && IsSlotActive(Pipe, Slot))
            break;
        UnlinkSlot(Host, Slot);
        KeMemoryBarrier();
        TakeResults(Pipe, Slot);
    }
    while (Pipe->Iso.FirstUsed != Pipe->Iso.FirstPending && IsFrameOver(IsoSlot(Pipe, Pipe->Iso.FirstUsed), Now))
        Pipe->Iso.FirstUsed++;
}

/* A transfer can be longer than the frame list. What has no place in it now gets one when the endpoint is polled */
MPSTATUS NTAPI EhciSubmitIsoTransfer(PVOID Extension, PVOID Endpoint, PUSBPORT_TRANSFER_PARAMETERS Parameters, PVOID Transfer, PUSBPORT_ISO_BLOCK Block)
{
    PEHCI_PIPE Pipe = Endpoint;
    PEHCI_ISO_JOB Job = Transfer;
    ULONG Now;

    if (Pipe->Place != EhciScheduled)
        return MP_STATUS_FAILURE;

    *Job = (EHCI_ISO_JOB){ .Ticket = Parameters, .Block = Block };
    InsertTailList(&Pipe->Jobs, &Job->Link);
    Now = EhciGetFrameNumber(Extension);
    RetireSlots(Extension, Pipe, Now);
    FillFrames(Extension, Pipe, Now);
    return MP_STATUS_SUCCESS;
}

/* The port driver waits for the last frame of the transfer, unless the controller stands still */
VOID EhciAbortIso(PEHCI_HOST Host, PEHCI_PIPE Pipe, PEHCI_ISO_JOB Job, PULONG Length)
{
    ULONG Number;

    if (Pipe->Place == EhciScheduled)
        RetireSlots(Host, Pipe, EhciGetFrameNumber(Host));
    for (Number = Pipe->Iso.FirstPending; Number != Pipe->Iso.NextFree; Number++)
    {
        PEHCI_ISO_SLOT Slot = IsoSlot(Pipe, Number);

        if (Slot->Job == Job)
        {
            UnlinkSlot(Host, Slot);
            Slot->Job = NULL;
        }
    }
    RemoveEntryList(&Job->Link);
    *Length = Job->Transferred;
}

VOID EhciPollIso(PEHCI_HOST Host, PEHCI_PIPE Pipe)
{
    ULONG Now;

    /* The port driver takes the transfers back after it has stopped the controller */
    if (Pipe->Place != EhciScheduled)
        return;
    Now = EhciGetFrameNumber(Host);
    RetireSlots(Host, Pipe, Now);
    FillFrames(Host, Pipe, Now);

    while (!IsListEmpty(&Pipe->Jobs))
    {
        PEHCI_ISO_JOB Job = CONTAINING_RECORD(Pipe->Jobs.Flink, EHCI_ISO_JOB, Link);

        if (Job->PendingSlots || Job->NextPacket != Job->Block->NumberOfPackets)
            break;
        RemoveEntryList(&Job->Link);
        EhciPacket.UsbPortCompleteIsoTransfer(Host, Pipe, Job->Ticket, Job->Transferred);
    }
}
