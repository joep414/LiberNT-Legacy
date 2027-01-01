/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Isochronous transfers of the EHCI miniport, at high speed and split, on a model of the controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci_fixture.h"

#define ISO USBPORT_TRANSFER_TYPE_ISOCHRONOUS

/* Packets of Bytes bytes, each of them Stride bytes behind the one before */
typedef struct _ISO_TRANSFER
{
    TEST_TRANSFER Test;
    PUSBPORT_ISO_BLOCK Block;
    ULONG Packets, Bytes, Stride;
} ISO_TRANSFER, *PISO_TRANSFER;

static ULONG Polls;
static UCHAR CleanFrameList[0x1000];

static ULONG CurrentFrame(VOID)
{
    return Packet->Get32BitFrameNumber(Extension);
}

static VOID PrepareIso(PISO_TRANSFER Iso, PTEST_PIPE Pipe, ULONG StartFrame, ULONG Packets, ULONG Bytes, ULONG Stride, ULONG Data, ULONG Offset)
{
    ULONG i;

    PrepareTransfer(&Iso->Test, Pipe->Hw->In, Data, Offset, Packets * Stride);
    Iso->Packets = Packets;
    Iso->Bytes = Bytes;
    Iso->Stride = Stride;
    Iso->Block = calloc(1, USBPORT_ISO_BLOCK_SIZE(Packets));
    Iso->Block->StartFrame = StartFrame;
    Iso->Block->NumberOfPackets = Packets;
    Iso->Block->SgList = Iso->Test.Sg;
    for (i = 0; i < Packets; i++)
    {
        Iso->Block->Packets[i].Offset = i * Stride;
        Iso->Block->Packets[i].Length = Bytes;
        Iso->Block->Packets[i].Status = USBD_STATUS_ISO_NOT_ACCESSED_BY_HW;
    }
}

/* The data of the packets is the pattern from Position on, with nothing for the gaps between them */
static VOID FillIso(PISO_TRANSFER Iso, PTEST_PIPE Pipe, ULONG Position)
{
    ULONG i, j;

    for (i = 0; i < Iso->Packets; i++)
    {
        for (j = 0; j < Iso->Bytes; j++)
            *DataByte(&Iso->Test, i * Iso->Stride + j) = HwPattern(Pipe->Hw->Address + Pipe->Hw->Endpoint, Position++);
    }
}

static MPSTATUS SubmitIso(PTEST_PIPE Pipe, PISO_TRANSFER Iso)
{
    MPSTATUS Status = Packet->SubmitIsoTransfer(Extension, Pipe->Endpoint, &Iso->Test.Parameters, Iso->Test.Miniport, Iso->Block);

    Iso->Test.IsQueued = Status == MP_STATUS_SUCCESS;
    return Status;
}

static VOID FreeIso(PISO_TRANSFER Iso)
{
    FreeTransfer(&Iso->Test);
    free(Iso->Block);
    Iso->Block = NULL;
}

/* The endpoint is polled after an interrupt only */
static VOID RunWithInterrupts(PTEST_PIPE Pipe, ULONG Microframes)
{
    ULONG Calls;

    while (Microframes--)
    {
        HwRun(1);
        Calls = EndpointCalls;
        if (Interrupt() && EndpointCalls != Calls)
        {
            Packet->PollEndpoint(Extension, Pipe->Endpoint);
            Polls++;
        }
    }
}

static VOID CompleteIso(PTEST_PIPE Pipe, PISO_TRANSFER Iso, PCSTR Name)
{
    ULONG i;

    for (i = 0; i < 20000 && !Iso->Test.Completions; i++)
        RunWithInterrupts(Pipe, 1);
    HOST_CHECK_MSG(Iso->Test.Completions == 1 && Iso->Test.Status == USBD_STATUS_SUCCESS, "%s: %u completions", Name, Iso->Test.Completions);
}

/* The controller walks the same list as before the endpoint was opened */
static VOID CloseIso(PTEST_PIPE Pipe, PCSTR Name)
{
    SetState(Pipe, USBPORT_ENDPOINT_REMOVE);
    Packet->CloseEndpoint(Extension, Pipe->Endpoint, FALSE);
    memset(Pipe->Endpoint, 0xCC, Packet->MiniPortEndpointSize);
    memset((PVOID)Pipe->Properties.BufferVA, 0xCC, Pipe->Properties.BufferLength);
    free(Pipe->Endpoint);
    Pipe->Hw->Address = 0xFF;
    HOST_CHECK_MSG(!memcmp(CleanFrameList, HwMap(HwOp(OP_PERIODIC)), sizeof(CleanFrameList)), "%s: a descriptor stays on the frame list", Name);
}

static VOID Start(VOID)
{
    StartController();
    memcpy(CleanFrameList, HwMap(HwOp(OP_PERIODIC)), sizeof(CleanFrameList));
}

/* The packets from First on are in the frames and microframes that the port driver has booked, starting with log entry Log */
static VOID CheckPlaces(PTEST_PIPE Pipe, PISO_TRANSFER Iso, ULONG First, ULONG Log, ULONG Interval, PCSTR Name)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Pipe->Properties;
    ULONG Frame = Iso->Block->StartFrame, Microframe, Bad = 0, i;

    Microframe = (ULONG)__builtin_ctz(Properties->InterruptScheduleMask);
    if (Properties->DeviceSpeed == UsbHighSpeed && Properties->Period > 8)
    {
        while (Frame % (Properties->Period / 8) != Properties->ScheduleOffset)
            Frame++;
    }
    for (i = First; i < Iso->Packets; i++, Log++)
    {
        Bad += Log >= HwIsoCount || HwIsoLog[Log].Pipe != Pipe->Hw || HwIsoLog[Log].Length != Iso->Bytes ||
               HwIsoLog[Log].Microframe != ((Frame * 8 + Microframe + i * Interval) & 0x3FFF);
    }
    HOST_CHECK_MSG(!Bad, "%s: %u of %u packets are not in their microframes", Name, Bad, Iso->Packets);
}

static VOID CheckResults(PISO_TRANSFER Iso, PTEST_PIPE Pipe, ULONG Position, PCSTR Name)
{
    ULONG i, j, Bad = 0, Wrong = 0;

    for (i = 0; i < Iso->Packets; i++)
    {
        Bad += Iso->Block->Packets[i].Status != USBD_STATUS_SUCCESS || Iso->Block->Packets[i].ActualLength != Iso->Bytes;
        for (j = 0; Pipe->Hw->In && j < Iso->Bytes; j++)
            Wrong += *DataByte(&Iso->Test, i * Iso->Stride + j) != HwPattern(Pipe->Hw->Address + Pipe->Hw->Endpoint, Position++);
    }
    HOST_CHECK_MSG(!Bad && Iso->Test.Length == Iso->Packets * Iso->Bytes, "%s: %u of %u packets have bad results, %u bytes", Name, Bad,
                   Iso->Packets, Iso->Test.Length);
    HOST_CHECK_MSG(!Wrong && !Pipe->Hw->OrderErrors, "%s: %u bytes are wrong, and %u that went out", Name, Wrong, Pipe->Hw->OrderErrors);
}

static VOID RunOne(PTEST_PIPE Pipe, ULONG Packets, ULONG Bytes, ULONG Stride, ULONG Offset, ULONG Interval, PCSTR Name)
{
    ISO_TRANSFER Iso;

    HwIsoCount = 0;
    PrepareIso(&Iso, Pipe, CurrentFrame() + 5, Packets, Bytes, Stride, 0, Offset);
    if (!Pipe->Hw->In)
        FillIso(&Iso, Pipe, Pipe->Hw->Received);
    HOST_CHECK(SubmitIso(Pipe, &Iso) == MP_STATUS_SUCCESS);
    CompleteIso(Pipe, &Iso, Name);
    HOST_CHECK_MSG(HwIsoCount == Packets, "%s: %u packets went over the bus, not %u", Name, HwIsoCount, Packets);
    CheckPlaces(Pipe, &Iso, 0, 0, Interval, Name);
    CheckResults(&Iso, Pipe, Pipe->Hw->Sent - Packets * Bytes, Name);
    FreeIso(&Iso);
}

static VOID TestHighSpeed(VOID)
{
    static const USHORT Sizes[] = { 0, 1, 188, 1023, 1024 };
    static const USHORT Offsets[] = { 0, 1, 0xC01, 0xFFF };
    ULONG Case, Period, Size, i;
    TEST_PIPE Pipe;
    char Name[80];

    Start();
    for (Case = 0; Case < 2 * 6 * 2; Case++)
    {
        Period = 1 << (Case / 2 % 6);
        OpenTransactions = Case >= 12 ? 3 : 1;
        Open(&Pipe, ISO, UsbHighSpeed, Case & 1, 1024, (UCHAR)Period, Period > 8 ? Period / 8 - 1 : 0);
        for (i = 0; i < RTL_NUMBER_OF(Sizes) * RTL_NUMBER_OF(Offsets); i++)
        {
            Size = Sizes[i % RTL_NUMBER_OF(Sizes)] * OpenTransactions;
            snprintf(Name, sizeof(Name), "%s, every %u microframes, %u bytes at %#x", Case & 1 ? "in" : "out", Period, Size,
                     Offsets[i / RTL_NUMBER_OF(Sizes)]);
            RunOne(&Pipe, 24, Size, max(Size, 1), Offsets[i / RTL_NUMBER_OF(Sizes)], Period, Name);
        }
        CloseIso(&Pipe, "high speed");
    }

    /* bInterval is longer than the longest period */
    OpenTransactions = 1;
    OpenInterval = 9;
    Open(&Pipe, ISO, UsbHighSpeed, TRUE, 64, 32, 2);
    RunOne(&Pipe, 8, 64, 64, 0, 256, "every 32 frames");
    CloseIso(&Pipe, "every 32 frames");
    OpenInterval = 0;
}

static VOID TestSplit(VOID)
{
    static const USHORT Sizes[] = { 0, 1, 187, 188, 189, 376, 377, 900, 1023 };
    static const USHORT Offsets[] = { 0, 1, 0xE01, 0xFFF };
    TEST_PIPE Pipe;
    char Name[80];
    ULONG i, j;

    Start();
    for (i = 0; i < 2 * RTL_NUMBER_OF(Sizes); i++)
    {
        /* The place of the endpoint leaves no room for the largest packet to come in */
        if ((i & 1) && Sizes[i / 2] > 900)
            continue;
        Open(&Pipe, ISO, UsbFullSpeed, i & 1, Sizes[i / 2], 1, 0);
        for (j = 0; j < RTL_NUMBER_OF(Offsets); j++)
        {
            snprintf(Name, sizeof(Name), "split %s, %u bytes at %#x", i & 1 ? "in" : "out", Sizes[i / 2], Offsets[j]);
            RunOne(&Pipe, 10, Sizes[i / 2], max(Sizes[i / 2], 1), Offsets[j], 8, Name);
        }
        CloseIso(&Pipe, "split");
    }
}

/* The data of the packets is so far apart that the seven pages of a descriptor are not enough for a frame */
static VOID TestGaps(VOID)
{
    TEST_PIPE Pipe;
    ULONG i;

    Start();
    for (i = 0; i < 2; i++)
    {
        Open(&Pipe, ISO, UsbHighSpeed, i & 1, 1024, 1, 0);
        RunOne(&Pipe, 80, 1024, 0x1800, 0xE01, 1, i & 1 ? "gaps in" : "gaps out");
        RunOne(&Pipe, 80, 100, 0x2000, 0, 1, i & 1 ? "large gaps in" : "large gaps out");
        CloseIso(&Pipe, "gaps");
    }
}

/* Some transfers are always under way, and the frame number passes the ends of the frame list and of its register */
static VOID TestStream(VOID)
{
    enum { Queued = 4, Frames = 10, Rounds = 500 };
    static const struct { USB_DEVICE_SPEED Speed; ULONG Size, PerFrame, Interval; UCHAR Period; } Modes[] =
    {
        { UsbFullSpeed, 192, 1, 8, 1 }, { UsbHighSpeed, 300, 2, 4, 4 }
    };
    ISO_TRANSFER Transfers[Queued];
    ULONG Mode, Packets, Next, i, Position;
    TEST_PIPE Pipe;
    PISO_TRANSFER Iso;

    Start();
    for (Mode = 0; Mode < 2 * RTL_NUMBER_OF(Modes); Mode++)
    {
        Open(&Pipe, ISO, Modes[Mode / 2].Speed, Mode & 1, Modes[Mode / 2].Size, Modes[Mode / 2].Period, 0);
        Packets = Frames * Modes[Mode / 2].PerFrame;
        Next = CurrentFrame() + 5;
        HwIsoCount = 0;
        for (i = Position = 0; i < Rounds + Queued; i++)
        {
            Iso = &Transfers[i % Queued];
            if (i >= Queued)
            {
                CompleteIso(&Pipe, Iso, "a stream");
                CheckPlaces(&Pipe, Iso, 0, (i - Queued) * Packets, Modes[Mode / 2].Interval, "a stream");
                CheckResults(Iso, &Pipe, (i - Queued) * Packets * Iso->Bytes, "a stream");
                FreeIso(Iso);
            }
            if (i >= Rounds)
                continue;
            PrepareIso(Iso, &Pipe, Next, Packets, Modes[Mode / 2].Size, Modes[Mode / 2].Size, i % Queued * 0x10000, i % 0x1000);
            if (!Pipe.Hw->In)
                FillIso(Iso, &Pipe, Position);
            Position += Packets * Iso->Bytes;
            Next += Frames;
            HOST_CHECK(SubmitIso(&Pipe, Iso) == MP_STATUS_SUCCESS);
        }
        CloseIso(&Pipe, "a stream");
    }
}

/* A request that is longer than the frame list and than the ring of descriptors: they are filled again in time */
static VOID TestLongTransfer(VOID)
{
    ULONG i;
    TEST_PIPE Pipe;

    Start();
    for (i = 0; i < 2; i++)
    {
        Open(&Pipe, ISO, UsbHighSpeed, i & 1, 16, 8, 0);
        Polls = 0;
        RunOne(&Pipe, 1024, 16, 16, 0, 8, "a long transfer");
        HOST_CHECK_MSG(Polls > 8 && Polls < 40, "a long transfer: %u polls", Polls);
        CloseIso(&Pipe, "a long transfer");
    }

    /* The interrupts are too far apart for this one, the timer of the port driver polls it */
    OpenInterval = 9;
    Open(&Pipe, ISO, UsbHighSpeed, TRUE, 16, 32, 0);
    {
        ISO_TRANSFER Iso;

        HwIsoCount = 0;
        PrepareIso(&Iso, &Pipe, (CurrentFrame() + 8) & ~3, 64, 16, 16, 0, 0);
        HOST_CHECK(SubmitIso(&Pipe, &Iso) == MP_STATUS_SUCCESS);
        for (i = 0; i < 10 && !Iso.Test.Completions; i++)
        {
            RunWithInterrupts(&Pipe, 500 * 8);
            Packet->PollEndpoint(Extension, Pipe.Endpoint);
        }
        HOST_CHECK(Iso.Test.Completions == 1 && HwIsoCount == 64);
        CheckPlaces(&Pipe, &Iso, 0, 0, 256, "a slow transfer");
        CheckResults(&Iso, &Pipe, 0, "a slow transfer");
        FreeIso(&Iso);
    }
    CloseIso(&Pipe, "a slow transfer");
    OpenInterval = 0;
}

/* One packet of eight fails, the others do not suffer. A device can send less than there is room for */
static VOID TestErrors(VOID)
{
    static const struct { ULONG Answer; USBD_STATUS Status; BOOLEAN IsSplitOnly; } Cases[] =
    {
        { HW_ANSWER_ERROR, USBD_STATUS_XACT_ERROR, FALSE }, { HW_ANSWER_BABBLE, USBD_STATUS_BABBLE_DETECTED, FALSE },
        { HW_ANSWER_BUFFER, USBD_STATUS_DATA_BUFFER_ERROR, FALSE }, { HW_ANSWER_MISSED, USBD_STATUS_XACT_ERROR, TRUE },
        { HW_ANSWER_STALL, USBD_STATUS_XACT_ERROR, TRUE }
    };
    ISO_TRANSFER Iso;
    TEST_PIPE Pipe;
    ULONG i, j, Bad;

    Start();
    for (i = 0; i < 2 * RTL_NUMBER_OF(Cases); i++)
    {
        if (Cases[i / 2].IsSplitOnly && !(i & 1))
            continue;
        Open(&Pipe, ISO, i & 1 ? UsbFullSpeed : UsbHighSpeed, TRUE, 200, 1, 0);
        Pipe.Hw->Answer = Cases[i / 2].Answer;
        Pipe.Hw->AnswerAfter = 3;
        Pipe.Hw->AnswerCount = 1;
        Pipe.Hw->IsoLength = 150;
        PrepareIso(&Iso, &Pipe, CurrentFrame() + 5, 8, 200, 200, 0, 0);
        HOST_CHECK(SubmitIso(&Pipe, &Iso) == MP_STATUS_SUCCESS);
        CompleteIso(&Pipe, &Iso, "an error");
        for (j = Bad = 0; j < 8; j++)
        {
            Bad += Iso.Block->Packets[j].Status != (j == 3 ? Cases[i / 2].Status : USBD_STATUS_SUCCESS) ||
                   Iso.Block->Packets[j].ActualLength != (j == 3 ? 0 : 150);
        }
        HOST_CHECK_MSG(!Bad && Iso.Test.Length == 7 * 150, "error %u, speed %u: %u bad results, %u bytes", Cases[i / 2].Answer, i & 1, Bad,
                       Iso.Test.Length);
        FreeIso(&Iso);
        CloseIso(&Pipe, "an error");
    }
}

/* Frames that have passed, or that the controller never gets to, end the transfer all the same */
static VOID TestMissed(VOID)
{
    ISO_TRANSFER Iso;
    TEST_PIPE Pipe;
    ULONG i, j, Bad;

    Start();
    for (i = 0; i < 2; i++)
    {
        Open(&Pipe, ISO, i ? UsbFullSpeed : UsbHighSpeed, TRUE, 100, i ? 1 : 8, 0);

        /* From the start of a frame on, so that the next one does not begin in between */
        while (HwOp(OP_FRAME) & 7)
            HwRun(1);
        HwIsoCount = 0;
        PrepareIso(&Iso, &Pipe, CurrentFrame() - 4, 8, 100, 100, 0, 0);
        HOST_CHECK(SubmitIso(&Pipe, &Iso) == MP_STATUS_SUCCESS);
        CompleteIso(&Pipe, &Iso, "late packets");
        for (j = Bad = 0; j < 8; j++)
            Bad += Iso.Block->Packets[j].Status != (j <= 4 ? USBD_STATUS_ISO_NOT_ACCESSED_BY_HW : USBD_STATUS_SUCCESS);
        HOST_CHECK_MSG(!Bad && HwIsoCount == 3 && Iso.Test.Length == 300, "late packets: %u bad results, %u on the bus", Bad, HwIsoCount);
        FreeIso(&Iso);

        /* The frame number jumps over all of them, so there is no interrupt either */
        HwIsoCount = 0;
        PrepareIso(&Iso, &Pipe, CurrentFrame() + 5, 8, 100, 100, 0, 0);
        HOST_CHECK(SubmitIso(&Pipe, &Iso) == MP_STATUS_SUCCESS);
        HwSetOp(OP_FRAME, (HwOp(OP_FRAME) + 20 * 8) & 0x3FFF);
        Packet->PollEndpoint(Extension, Pipe.Endpoint);
        HOST_CHECK(Iso.Test.Completions == 1 && !Iso.Test.Length && !HwIsoCount);
        for (j = Bad = 0; j < 8; j++)
            Bad += Iso.Block->Packets[j].Status != USBD_STATUS_ISO_NOT_ACCESSED_BY_HW;
        HOST_CHECK_MSG(!Bad, "missed packets: %u bad results", Bad);
        FreeIso(&Iso);
        CloseIso(&Pipe, "missed packets");
    }
}

/* A transfer that is taken back leaves nothing for the controller, and the next one goes on */
static VOID TestAbort(VOID)
{
    ISO_TRANSFER First, Second;
    TEST_PIPE Pipe;
    ULONG Start1, i, Length;

    Start();
    for (i = 0; i < 2; i++)
    {
        Open(&Pipe, ISO, i ? UsbFullSpeed : UsbHighSpeed, TRUE, 100, i ? 1 : 8, 0);
        HwIsoCount = 0;
        Start1 = CurrentFrame() + 5;
        PrepareIso(&First, &Pipe, Start1, 8, 100, 100, 0, 0);
        PrepareIso(&Second, &Pipe, Start1 + 8, 8, 100, 100, 0x10000, 0);
        HOST_CHECK(SubmitIso(&Pipe, &First) == MP_STATUS_SUCCESS && SubmitIso(&Pipe, &Second) == MP_STATUS_SUCCESS);
        Packet->SetEndpointState(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_PAUSED);
        HOST_CHECK(Packet->GetEndpointState(Extension, Pipe.Endpoint) == USBPORT_ENDPOINT_PAUSED);
        Length = Abort(&Pipe, &First.Test);
        HOST_CHECK(!Length);
        FreeIso(&First);
        CompleteIso(&Pipe, &Second, "the transfer behind an aborted one");
        HOST_CHECK_MSG(HwIsoCount == 8, "%u packets went over the bus, not 8", HwIsoCount);
        CheckPlaces(&Pipe, &Second, 0, 0, 8, "the transfer behind an aborted one");
        CheckResults(&Second, &Pipe, 0, "the transfer behind an aborted one");
        FreeIso(&Second);

        /* After its last frame, as the port driver does it */
        PrepareIso(&First, &Pipe, CurrentFrame() + 5, 8, 100, 100, 0, 0);
        HOST_CHECK(SubmitIso(&Pipe, &First) == MP_STATUS_SUCCESS);
        HwRun(20 * 8);
        Length = Abort(&Pipe, &First.Test);
        HOST_CHECK_MSG(Length == 800 && !First.Test.Completions, "%u bytes of an aborted transfer", Length);
        FreeIso(&First);
        CloseIso(&Pipe, "an aborted transfer");
    }
}

/* The endpoint moves to other microframes while its packets are on the frame list. The controller checks the masks */
static VOID TestMove(VOID)
{
    USBPORT_ENDPOINT_PROPERTIES Properties;
    ISO_TRANSFER Iso;
    TEST_PIPE Pipe;

    Start();
    Open(&Pipe, ISO, UsbFullSpeed, TRUE, 100, 1, 0);
    HwIsoCount = 0;
    PrepareIso(&Iso, &Pipe, CurrentFrame() + 5, 20, 100, 100, 0, 0);
    HOST_CHECK(SubmitIso(&Pipe, &Iso) == MP_STATUS_SUCCESS);
    Properties = Pipe.Properties;
    Properties.InterruptScheduleMask = 0x04;
    Properties.SplitCompletionMask = 0x70;
    Packet->RebalanceEndpoint(Extension, &Properties, Pipe.Endpoint);
    Pipe.Properties = Properties;
    Pipe.Hw->StartMask = 0x04;
    Pipe.Hw->CompleteMask = 0x70;
    CompleteIso(&Pipe, &Iso, "another place");
    CheckPlaces(&Pipe, &Iso, 0, 0, 8, "another place");
    CheckResults(&Iso, &Pipe, 0, "another place");
    FreeIso(&Iso);

    /* These calls have nothing to do, but they come */
    Packet->SetEndpointDataToggle(Extension, Pipe.Endpoint, 0);
    Packet->SetEndpointStatus(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_RUN);
    HOST_CHECK(Packet->GetEndpointStatus(Extension, Pipe.Endpoint) == USBPORT_ENDPOINT_RUN);
    CloseIso(&Pipe, "another place");
}

/* An interrupt endpoint comes and goes while packets are on the frame list: both are served, and the list is as before */
static VOID TestNeighbour(VOID)
{
    TEST_PIPE Pipe, Interrupt;
    ISO_TRANSFER Iso;
    ULONG i, Round;

    Start();
    for (i = 0; i < 2; i++)
    {
        Open(&Pipe, ISO, i ? UsbFullSpeed : UsbHighSpeed, TRUE, 100, i ? 1 : 8, 0);
        HwIsoCount = 0;
        PrepareIso(&Iso, &Pipe, CurrentFrame() + 5, 200, 100, 100, 0, 0);
        HOST_CHECK(SubmitIso(&Pipe, &Iso) == MP_STATUS_SUCCESS);
        for (Round = 0; Round < 3; Round++)
        {
            RunWithInterrupts(&Pipe, 10 * 8);
            Open(&Interrupt, USBPORT_TRANSFER_TYPE_INTERRUPT, UsbHighSpeed, TRUE, 64, 8, 0);
            Interrupt.Hw->Visits = 0;
            RunWithInterrupts(&Pipe, 20 * 8);
            HOST_CHECK_MSG(Interrupt.Hw->Visits == 20, "the interrupt endpoint had %u visits, not 20", Interrupt.Hw->Visits);
            SetState(&Interrupt, USBPORT_ENDPOINT_REMOVE);
            Packet->CloseEndpoint(Extension, Interrupt.Endpoint, FALSE);
            Interrupt.Hw->Address = 0xFF;
            free(Interrupt.Endpoint);
        }
        CompleteIso(&Pipe, &Iso, "a neighbour");
        HOST_CHECK_MSG(HwIsoCount == 200, "a neighbour: %u packets went over the bus, not 200", HwIsoCount);
        CheckPlaces(&Pipe, &Iso, 0, 0, 8, "a neighbour");
        CheckResults(&Iso, &Pipe, 0, "a neighbour");
        FreeIso(&Iso);
        CloseIso(&Pipe, "a neighbour");
    }
}

/* The translator is in the controller itself: the port driver gives no hub, and the controller wants 0 */
static VOID TestOwnTranslator(VOID)
{
    USBPORT_ENDPOINT_PROPERTIES Properties;
    TEST_PIPE Pipe;

    Start();
    Open(&Pipe, ISO, UsbFullSpeed, TRUE, 100, 1, 0);
    Properties = Pipe.Properties;
    Properties.HubAddr = MAXUSHORT;
    HOST_CHECK(Packet->ReopenEndpoint(Extension, &Properties, Pipe.Endpoint) == MP_STATUS_SUCCESS);
    Pipe.Hw->Hub = 0;
    RunOne(&Pipe, 10, 100, 100, 0, 8, "an own translator");
    CloseIso(&Pipe, "an own translator");
}

/* The registers and the schedule are gone, and the port driver takes back what is left */
static VOID TestStop(VOID)
{
    ISO_TRANSFER Iso;
    TEST_PIPE Pipe;

    Start();
    Open(&Pipe, ISO, UsbHighSpeed, TRUE, 100, 8, 0);
    PrepareIso(&Iso, &Pipe, CurrentFrame() + 5, 8, 100, 100, 0, 0);
    HOST_CHECK(SubmitIso(&Pipe, &Iso) == MP_STATUS_SUCCESS);
    Packet->StopController(Extension, TRUE);
    HwUnmapped = TRUE;
    memset((PVOID)Resources.StartVA, 0xCC, Packet->MiniPortResourcesSize);

    Packet->PollEndpoint(Extension, Pipe.Endpoint);
    HOST_CHECK(!Iso.Test.Completions && !Abort(&Pipe, &Iso.Test));
    FreeIso(&Iso);
    Packet->SetEndpointState(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_REMOVE);
    HOST_CHECK(Packet->GetEndpointState(Extension, Pipe.Endpoint) == USBPORT_ENDPOINT_REMOVE);
    Packet->CloseEndpoint(Extension, Pipe.Endpoint, FALSE);
    free(Pipe.Endpoint);
}

int main(int argc, char **argv)
{
    static VOID (*const Cases[])(VOID) =
    {
        TestHighSpeed, TestSplit, TestGaps, TestStream, TestLongTransfer, TestErrors, TestMissed, TestAbort, TestMove,
        TestNeighbour, TestOwnTranslator, TestStop
    };
    static const PCSTR Names[] =
    {
        "high speed", "split", "gaps", "stream", "long transfer", "errors", "missed", "abort", "move", "neighbour", "own translator", "stop"
    };

    return RunCases(Cases, Names, RTL_NUMBER_OF(Cases), argc, argv);
}
