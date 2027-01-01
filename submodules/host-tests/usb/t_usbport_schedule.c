/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where the periodic pipes of a USB 2.0 bus get their bus time, and what the miniport hears of it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_devices.h"

#define MAX_OPEN         96
#define TRANSLATORS      3
#define MICROFRAME_LIMIT 7000 /* bytes at high speed */
#define FRAME_LIMIT      1157 /* bytes at full speed */
#define FRAME_START      36

typedef struct _OPEN_PIPE
{
    PUSBPORT_DEVICE Device;
    PUSBPORT_PIPE Pipe;
    USBPORT_ENDPOINT_PROPERTIES Told; /* what the miniport has heard last */
} OPEN_PIPE;

static OPEN_PIPE Open[MAX_OPEN];
static ULONG OpenCount;
static ULONG Moves;
static ULONG FreeTime[32];
static PUSBPORT_DEVICE Hub, HighSpeed, Slow[TRANSLATORS], Slower[TRANSLATORS];

#define PROPERTIES(Number) (&Open[Number].Pipe->Endpoint->EndpointProperties)

static VOID NTAPI MoveEndpoint(PVOID MiniPortExtension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID MiniPortEndpoint)
{
    ULONG i;

    CHECK_LOCKED("RebalanceEndpoint");
    for (i = 0; i < OpenCount && (PVOID)(Open[i].Pipe->Endpoint + 1) != MiniPortEndpoint; i++)
        ;
    HOST_CHECK_MSG(i < OpenCount && Properties == PROPERTIES(i), "RebalanceEndpoint got an endpoint that is not open");
    if (i < OpenCount)
        Open[i].Told = *Properties;
    Moves++;
}

static VOID Prepare(ULONG Flags)
{
    ULONG i;

    StartBus(USB_MINIPORT_FLAGS_USB2 | Flags, TOTAL_USB20_BUS_BANDWIDTH);
    Interface.Packet.RebalanceEndpoint = MoveEndpoint;
    OpenCount = Moves = 0;
    memcpy(FreeTime, Extension->Bandwidth, sizeof(FreeTime));
    HighSpeed = Attach(Root, 2, UsbHighSpeed);
    if (Flags & USB_MINIPORT_FLAGS_USB2_DIRECT_FSLS)
    {
        Slow[0] = Attach(Root, 1, UsbFullSpeed);
        return;
    }
    Hub = Attach(Root, 1, UsbHighSpeed);
    HOST_CHECK(USBPORT_Initialize20Hub(&Fdo, Hub, TRANSLATORS) == STATUS_SUCCESS);
    for (i = 0; i < TRANSLATORS; i++)
    {
        Slow[i] = Attach(Hub, (USHORT)i + 1, UsbFullSpeed);
        Slower[i] = Attach(Hub, (USHORT)i + 1, UsbLowSpeed);
    }
}

static BOOLEAN OpenPipeOf(ULONG Type, PUSBPORT_DEVICE Device, UCHAR Address, USHORT PacketSize, UCHAR Interval)
{
    OPEN_PIPE *New = &Open[OpenCount];
    USBD_STATUS Status = USBD_STATUS_SUCCESS;

    if (OpenCount == MAX_OPEN)
        HostFail("too many pipes");
    New->Device = Device;
    New->Pipe = malloc(sizeof(*New->Pipe));
    InitPipe(New->Pipe, Type, Address, PacketSize, Interval);
    if (!NT_SUCCESS(USBPORT_OpenPipe(&Fdo, Device, New->Pipe, &Status)))
    {
        free(New->Pipe);
        HOST_CHECK_MSG(Status == USBD_STATUS_NO_BANDWIDTH, "a pipe is refused with 0x%x", (unsigned)Status);
        return FALSE;
    }
    New->Told = New->Pipe->Endpoint->EndpointProperties;
    OpenCount++;
    return TRUE;
}

static BOOLEAN OpenPipe(PUSBPORT_DEVICE Device, UCHAR Address, USHORT PacketSize, UCHAR Interval)
{
    return OpenPipeOf(USB_ENDPOINT_TYPE_INTERRUPT, Device, Address, PacketSize, Interval);
}

static BOOLEAN OpenIso(PUSBPORT_DEVICE Device, UCHAR Address, USHORT PacketSize)
{
    return OpenPipeOf(USB_ENDPOINT_TYPE_ISOCHRONOUS, Device, Address, PacketSize, 1);
}

/* The last pipe gets the number of the closed one */
static VOID ClosePipe(ULONG Number)
{
    OPEN_PIPE Old = Open[Number];

    USBPORT_ClosePipe(Old.Device, &Fdo, Old.Pipe);
    Open[Number] = Open[--OpenCount];
    free(Old.Pipe);
    Settle();
}

static VOID CloseAll(const char *Name)
{
    ULONG i;

    while (OpenCount)
        ClosePipe(OpenCount - 1);
    for (i = 0; i < 32 && Extension->Bandwidth[i] == FreeTime[i]; i++)
        ;
    HOST_CHECK_MSG(i == 32, "%s: without pipes frame %u has %u bit times free, not %u", Name, (unsigned)i,
                   (unsigned)Extension->Bandwidth[i % 32], (unsigned)FreeTime[i % 32]);
}

/*
 * An isochronous pipe has all of its splits in one frame: 188 bytes at most with a start split, or complete splits from the
 * second microframe after the start split on, at least one for every microframe that the data takes
 */
static BOOLEAN IsIsoPlace(PUSBPORT_ENDPOINT_PROPERTIES Properties, ULONG Start)
{
    ULONG Count = Properties->TotalMaxPacketSize ? (Properties->TotalMaxPacketSize + 187) / 188 : 1, Complete;

    if (Properties->Period != 1 || Properties->ScheduleOffset)
        return FALSE;
    if (Properties->Direction == USBPORT_TRANSFER_DIRECTION_OUT)
        return Start + Count <= 8 && Properties->InterruptScheduleMask == ((1 << Count) - 1) << Start && !Properties->SplitCompletionMask;
    for (Complete = 0; Start + 2 + Complete < 8 && (Properties->SplitCompletionMask & (1 << (Start + 2 + Complete))); Complete++)
        ;
    return Properties->InterruptScheduleMask == 1 << Start && Properties->SplitCompletionMask == ((1 << Complete) - 1) << (Start + 2) &&
           Complete >= Count;
}

/* USB 2.0, 11.18: what every schedule has to keep to. The bus times come from the sizes of the pipes. */
static VOID CheckSchedule(const char *Name)
{
    static ULONG HighTime[256], FrameTime[TRANSLATORS][32], StartSplits[TRANSLATORS][256];
    PUSBPORT_ENDPOINT_PROPERTIES Properties;
    ULONG i, j, k, Tt, Time, Start, Mask, Wrong = 0, Untold = 0, Lost = 0;
    BOOLEAN IsIso;

    memset(HighTime, 0, sizeof(HighTime));
    memset(FrameTime, 0, sizeof(FrameTime));
    memset(StartSplits, 0, sizeof(StartSplits));
    for (i = 0; i < OpenCount; i++)
    {
        Properties = PROPERTIES(i);
        Untold += Properties->Period != Open[i].Told.Period || Properties->ScheduleOffset != Open[i].Told.ScheduleOffset ||
                  Properties->InterruptScheduleMask != Open[i].Told.InterruptScheduleMask ||
                  Properties->SplitCompletionMask != Open[i].Told.SplitCompletionMask;
        IsIso = Properties->TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS;
        for (Start = 0; Start < 8 && !(Properties->InterruptScheduleMask & (1 << Start)); Start++)
            ;
        if (!IsIso && Start < 8 && Properties->InterruptScheduleMask != 1 << Start)
            Start = 8;
        if (Start == 8 || !Properties->Period || (Properties->Period & (Properties->Period - 1)))
        {
            Wrong++;
            continue;
        }

        if (Open[i].Device->DeviceSpeed == UsbHighSpeed)
        {
            Time = 100 + (Properties->Direction == USBPORT_TRANSFER_DIRECTION_OUT ? 45 : 25) + Properties->TotalMaxPacketSize * 17 / 16;
            Wrong += Properties->SplitCompletionMask || Properties->ScheduleOffset * 8 + Start >= Properties->Period || Properties->UsbBandwidth != Time * 8;
            for (j = Properties->ScheduleOffset * 8 + Start; j < 256; j += Properties->Period)
                HighTime[j] += Time;
            continue;
        }

        Mask = 7 << (Start + 2);
        Mask = (Mask | Mask >> 8) & 0xFF;
        Time = Properties->TotalMaxPacketSize + 14;
        if (Open[i].Device->DeviceSpeed == UsbLowSpeed)
            Time = Properties->TotalMaxPacketSize * 8 + 118;
        if (IsIso)
        {
            Time = Properties->TotalMaxPacketSize + 10;
            Wrong += !IsIsoPlace(Properties, Start) || Properties->UsbBandwidth != Time * 8;
        }
        else
        {
            Wrong += Properties->SplitCompletionMask != Mask || Properties->ScheduleOffset >= Properties->Period || Properties->UsbBandwidth != Time * 8;
        }
        Lost += Start > 3 && Properties->Period != 1;
        for (Tt = 0; Tt < TRANSLATORS - 1 && Open[i].Device != Slow[Tt] && Open[i].Device != Slower[Tt]; Tt++)
            ;
        for (j = Properties->ScheduleOffset; j < 32; j += Properties->Period)
        {
            FrameTime[Tt][j] += Time;
            for (k = 0; k < 8; k++)
                StartSplits[Tt][j * 8 + k] += (Properties->InterruptScheduleMask >> k) & 1;
        }
    }
    HOST_CHECK_MSG(!Wrong, "%s: %u of %u pipes have a place that does not exist", Name, (unsigned)Wrong, (unsigned)OpenCount);
    HOST_CHECK_MSG(!Untold, "%s: the miniport has old places for %u of %u pipes", Name, (unsigned)Untold, (unsigned)OpenCount);
    HOST_CHECK_MSG(!Lost, "%s: %u pipes have complete splits in frames in which nobody looks at them", Name, (unsigned)Lost);

    for (i = 0; i < 256 && HighTime[i] <= MICROFRAME_LIMIT; i++)
        ;
    HOST_CHECK_MSG(i == 256, "%s: microframe %u has %u bytes", Name, (unsigned)i, (unsigned)HighTime[i % 256]);
    for (Tt = 0; Tt < TRANSLATORS; Tt++)
    {
        for (i = 0; i < 256 && FrameTime[Tt][i / 8] <= FRAME_LIMIT - FRAME_START && StartSplits[Tt][i] <= 16; i++)
            ;
        HOST_CHECK_MSG(i == 256, "%s: frame %u of translator %u has %u bytes and %u start splits in a microframe", Name, (unsigned)i / 8, (unsigned)Tt,
                       (unsigned)FrameTime[Tt][i / 8 % 32], (unsigned)StartSplits[Tt][i % 256]);
    }
}

static VOID CheckPlace(ULONG Number, ULONG Period, ULONG Offset, ULONG StartMask, ULONG CompleteMask, const char *Name)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = PROPERTIES(Number);

    HOST_CHECK_MSG(Properties->Period == Period && Properties->ScheduleOffset == Offset && Properties->InterruptScheduleMask == StartMask &&
                   Properties->SplitCompletionMask == CompleteMask,
                   "%s: pipe %u has period %u, frame %u, masks %x and %x, not %u, %u, %x and %x", Name, (unsigned)Number, Properties->Period,
                   (unsigned)Properties->ScheduleOffset, Properties->InterruptScheduleMask, Properties->SplitCompletionMask, (unsigned)Period,
                   (unsigned)Offset, (unsigned)StartMask, (unsigned)CompleteMask);
}

static VOID TestHighSpeedPlaces(VOID)
{
    ULONG i;

    Prepare(0);
    for (i = 0; i < 8; i++)
        HOST_CHECK(OpenPipe(HighSpeed, 0x81, 64, 4));
    for (i = 0; i < 8; i++)
        CheckPlace(i, 8, 0, 1 << i, 0, "a pipe for every microframe");
    HOST_CHECK(!Moves);

    /* The next ones go where the least time is taken */
    ClosePipe(5);
    HOST_CHECK(OpenPipe(HighSpeed, 0x82, 8, 4));
    CheckPlace(7, 8, 0, 1 << 5, 0, "the microframe of a pipe that is closed");
    HOST_CHECK(OpenPipe(HighSpeed, 0x83, 8, 4));
    CheckPlace(8, 8, 0, 1 << 5, 0, "the microframe with the smallest pipe");
    CheckSchedule("high speed");
    CloseAll("high speed");

    for (i = 0; i < 32; i++)
        HOST_CHECK(OpenPipe(HighSpeed, 0x81, 64, 6));
    for (i = 0; i < 32; i++)
        CheckPlace(i, 32, i / 8, 1 << (i % 8), 0, "a pipe for every microframe of four frames");
    CheckSchedule("four frames");
    CloseAll("four frames");
}

/* A pipe with three transactions in a microframe takes the time of three */
static VOID TestHighSpeedLimit(VOID)
{
    Prepare(0);
    HOST_CHECK(OpenPipe(HighSpeed, 0x81, 0x1400, 1) && OpenPipe(HighSpeed, 0x02, 0x1400, 1));
    HOST_CHECK_MSG(PROPERTIES(0)->UsbBandwidth == 3389 * 8, "3 transactions of 1024 bytes take %u bits", (unsigned)PROPERTIES(0)->UsbBandwidth);
    CheckSchedule("two large pipes");
    HOST_CHECK_MSG(!OpenPipe(HighSpeed, 0x83, 0x1400, 1), "there is no room for a third large pipe");
    HOST_CHECK_MSG(!OpenPipe(HighSpeed, 0x83, 0x1400, 4), "there is no microframe for a third large pipe");
    HOST_CHECK(OpenPipe(HighSpeed, 0x83, 8, 1));
    HOST_CHECK_MSG(!OpenPipe(HighSpeed, 0x84, 8, 1), "a microframe has more than %u bytes", MICROFRAME_LIMIT);
    CheckSchedule("a full bus");
    ClosePipe(0);
    HOST_CHECK(OpenPipe(HighSpeed, 0x81, 0x1400, 1));
    CloseAll("a full bus");
}

/* The time that a translator has in a frame: 14 transactions of 64 bytes, and the frame has started before the first one */
static VOID TestFullSpeedPlaces(VOID)
{
    static const UCHAR Starts[] = { 0, 0, 1, 1, 1, 2, 2, 3, 3, 3, 4, 4, 5, 5 };
    static const UCHAR Complete[] = { 0x1C, 0x38, 0x70, 0xE0, 0xC1, 0x83 };
    ULONG i;

    Prepare(0);
    for (i = 0; i < RTL_NUMBER_OF(Starts); i++)
        HOST_CHECK(OpenPipe(Slow[0], 0x81, 64, 1));
    HOST_CHECK_MSG(!OpenPipe(Slow[0], 0x81, 64, 1), "a frame has more than %u bytes", FRAME_LIMIT);
    HOST_CHECK(OpenPipe(Slow[0], 0x02, 8, 1));
    HOST_CHECK(!OpenPipe(Slow[0], 0x02, 8, 1));
    for (i = 0; i < RTL_NUMBER_OF(Starts); i++)
        CheckPlace(i, 1, 0, 1 << Starts[i], Complete[Starts[i]], "full speed");
    CheckPlace(i, 1, 0, 1 << 6, 0x07, "the last transaction of a frame");
    CheckSchedule("full speed");
    HOST_CHECK(!Moves);

    /* Another translator has a bus of its own */
    HOST_CHECK(OpenPipe(Slow[1], 0x81, 64, 1));
    CheckPlace(15, 1, 0, 0x01, 0x1C, "the second translator");

    /* The pipes behind a closed one move up */
    ClosePipe(15);
    ClosePipe(0);
    HOST_CHECK_MSG(Moves, "nothing moves to the free place");
    CheckSchedule("a closed pipe");
    CloseAll("full speed");
}

static VOID TestLowSpeedPlaces(VOID)
{
    ULONG i;

    Prepare(0);
    for (i = 0; i < 16; i++)
        HOST_CHECK(OpenPipe(Slower[0], 0x81, 8, 10));
    for (i = 0; i < 16; i++)
        CheckPlace(i, 8, i % 8, i < 8 ? 0x01 : 0x02, i < 8 ? 0x1C : 0x38, "low speed");
    HOST_CHECK(!Moves);

    /* A pipe with a longer period goes first, and those of its frame give way */
    HOST_CHECK(OpenPipe(Slower[0], 0x81, 8, 32));
    CheckPlace(16, 32, 0, 0x01, 0x1C, "a longer period");
    CheckPlace(0, 8, 0, 0x02, 0x38, "behind the longer period");
    CheckPlace(8, 8, 0, 0x04, 0x70, "behind the longer period");
    HOST_CHECK_MSG(Moves == 2, "%u pipes have moved, not 2", (unsigned)Moves);
    CheckSchedule("low speed");
    ClosePipe(16);
    CheckPlace(0, 8, 0, 0x01, 0x1C, "in front again");
    HOST_CHECK(Moves == 4);
    CloseAll("low speed");
}

/* The complete splits of a late transaction are in the next frame, and there the controller only looks at pipes of every frame */
static VOID TestLatePlaces(VOID)
{
    ULONG i;

    Prepare(0);
    for (i = 0; i < 20; i++)
        HOST_CHECK(OpenPipe(Slow[0], 0x81, 64, 2));
    for (i = 0; i < 20; i++)
        HOST_CHECK(PROPERTIES(i)->Period == 2 && PROPERTIES(i)->ScheduleOffset == i % 2);
    HOST_CHECK(OpenPipe(Slow[0], 0x81, 64, 2));
    CheckPlace(20, 1, 0, 1 << 4, 0xC1, "a late pipe");
    CheckSchedule("a late pipe");

    /* The new pipe moves the last one of each frame */
    ClosePipe(20);
    Moves = 0;
    HOST_CHECK(OpenPipe(Slow[0], 0x81, 64, 4));
    CheckPlace(20, 4, 0, 0x01, 0x1C, "in front of all");
    CheckPlace(18, 1, 0, 1 << 4, 0xC1, "a pipe that has become late");
    CheckSchedule("a pipe that has become late");
    CloseAll("late pipes");
}

/* A headset: volume buttons, speakers and a microphone behind one translator */
static VOID TestHeadset(VOID)
{
    Prepare(0);
    HOST_CHECK(OpenPipe(Slow[0], 0x81, 8, 8));
    CheckPlace(0, 8, 0, 0x01, 0x1C, "buttons");

    HOST_CHECK_MSG(OpenIso(Slow[0], 0x02, 192), "there is no room for the speakers");
    CheckPlace(1, 1, 0, 0x03, 0, "speakers");
    CheckPlace(0, 8, 0, 0x02, 0x38, "buttons behind the speakers");
    HOST_CHECK_MSG(Moves == 1, "%u pipes have moved, not 1", (unsigned)Moves);

    HOST_CHECK_MSG(OpenIso(Slow[0], 0x83, 96), "there is no room for the microphone");
    CheckPlace(2, 1, 0, 0x02, 0x38, "microphone");
    CheckPlace(1, 1, 0, 0x03, 0, "speakers with the microphone");
    CheckPlace(0, 8, 0, 0x02, 0x38, "buttons behind the microphone");
    CheckSchedule("a headset");

    /* The microphone moves up and gets the number of the speakers */
    ClosePipe(1);
    CheckPlace(1, 1, 0, 0x01, 0x1C, "microphone alone");
    CheckPlace(0, 8, 0, 0x01, 0x1C, "buttons behind the microphone alone");
    CheckSchedule("a microphone");
    CloseAll("a headset");
}

static VOID TestIsoSizes(VOID)
{
    ULONG Size, Count, Last;

    for (Size = 1; Size <= 1023; Size += Size % 188 == 187 || Size % 188 == 0 || Size >= 1006 ? 1 : min(17, 187 - Size % 188))
    {
        BlockCount = 0;
        Prepare(0);
        Count = (Size + 187) / 188;
        HOST_CHECK_MSG(OpenIso(Slow[0], 0x01, (USHORT)Size), "%u bytes out are refused", (unsigned)Size);
        CheckPlace(0, 1, 0, (1 << Count) - 1, 0, "isochronous out");
        CheckSchedule("isochronous out");
        CloseAll("isochronous out");

        /* Complete splits until two microframes after the last data, but not in the next frame */
        Last = (FRAME_START + Size + 9) / 188;
        Count = min(Last + 3, 6);
        HOST_CHECK_MSG(OpenIso(Slow[0], 0x81, (USHORT)Size), "%u bytes in are refused", (unsigned)Size);
        CheckPlace(0, 1, 0, 0x01, ((1 << Count) - 1) << 2, "isochronous in");
        CheckSchedule("isochronous in");
        CloseAll("isochronous in");
    }
}

static VOID TestIsoLimit(VOID)
{
    Prepare(0);
    HOST_CHECK(OpenIso(Slow[0], 0x01, 1023));
    HOST_CHECK_MSG(!OpenIso(Slow[0], 0x02, 1023), "two pipes of 1023 bytes are in one frame");
    HOST_CHECK_MSG(OpenIso(Slow[1], 0x02, 1023), "another translator has no room");
    CheckSchedule("large isochronous pipes");
    CloseAll("large isochronous pipes");

    /* What comes in has to end earlier than what goes out: the complete splits are in the same frame */
    HOST_CHECK(OpenIso(Slow[0], 0x01, 100));
    HOST_CHECK_MSG(!OpenIso(Slow[0], 0x82, 980), "data comes in after the last complete split of the frame");
    HOST_CHECK(OpenIso(Slow[0], 0x82, 970));
    CheckPlace(1, 1, 0, 0x01, 0xFC, "a pipe that ends with the last complete split");
    ClosePipe(1);
    HOST_CHECK(OpenIso(Slow[0], 0x02, 980));
    CheckPlace(1, 1, 0, 0x3F, 0, "a pipe that ends with the frame");
    CheckSchedule("full frames");
    CloseAll("full frames");

    /* The pipes that are there stay where they are when there is no room in front of them */
    while (OpenPipe(Slow[0], 0x81, 64, 1))
        ;
    Moves = 0;
    HOST_CHECK_MSG(!OpenIso(Slow[0], 0x02, 192), "a full frame has room for an isochronous pipe");
    HOST_CHECK_MSG(!Moves, "%u pipes have moved for a pipe that is refused", (unsigned)Moves);
    CheckSchedule("a refused isochronous pipe");
    CloseAll("a refused isochronous pipe");

    /* Behind a large pipe the interrupt pipe has its complete splits in the next frame */
    HOST_CHECK(OpenPipe(Slow[0], 0x81, 8, 8));
    HOST_CHECK(OpenIso(Slow[0], 0x82, 800));
    CheckPlace(0, 1, 0, 0x10, 0xC1, "a pipe behind a large one");
    HOST_CHECK(Moves == 1);
    CheckSchedule("a large pipe in front");
    CloseAll("a large pipe in front");
}

static VOID TestBusTime(VOID)
{
    ULONG i;

    Prepare(0);
    HOST_CHECK_MSG(!memcmp(FreeTime, Extension->Bandwidth, sizeof(FreeTime)), "translators without pipes take %u bit times of a frame",
                   (unsigned)(FreeTime[0] - Extension->Bandwidth[0]));

    HOST_CHECK(OpenPipe(HighSpeed, 0x81, 64, 6));
    for (i = 0; i < 32 && FreeTime[i] - Extension->Bandwidth[i] == (i % 4 ? 0 : 193 * 64); i++)
        ;
    HOST_CHECK_MSG(i == 32, "high speed: %u bit times of frame %u are taken", (unsigned)(FreeTime[i % 32] - Extension->Bandwidth[i % 32]), (unsigned)i);
    ClosePipe(0);

    /* The splits and not the time on the slow bus: 138 bytes for a complete split and 8 of data */
    HOST_CHECK(OpenPipe(Slow[0], 0x81, 8, 8));
    for (i = 0; i < 32 && FreeTime[i] - Extension->Bandwidth[i] == (i % 8 ? i % 8 == 7 ? 139 * 64 : 0 : 146 * 64); i++)
        ;
    HOST_CHECK_MSG(i == 32, "full speed: %u bit times of frame %u are taken", (unsigned)(FreeTime[i % 32] - Extension->Bandwidth[i % 32]), (unsigned)i);
    CloseAll("bus time");
}

static VOID TestNoMemory(VOID)
{
    Prepare(0);
    HOST_CHECK(OpenPipe(HighSpeed, 0x81, 0x1400, 1) && OpenPipe(HighSpeed, 0x82, 0x1400, 1));
    HostPoolFailAfter = 0;
    USBPORT_FreeBandwidthUSB2(&Fdo, Open[1].Pipe->Endpoint);
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(OpenPipe(HighSpeed, 0x83, 0x1400, 1), "the time of a pipe is lost when it is closed without memory");
    HOST_CHECK_MSG(FreeTime[0] - Extension->Bandwidth[0] == 2 * 3389 * 64 || !Extension->Bandwidth[0], "%u bit times are taken",
                   (unsigned)(FreeTime[0] - Extension->Bandwidth[0]));
    CloseAll("no memory");
}

static ULONG Seed;

static ULONG Random(ULONG Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 16) % Limit;
}

static VOID TestRandom(ULONG Flags, ULONG Rounds, BOOLEAN HasIso, const char *Name)
{
    static USBPORT_ENDPOINT_PROPERTIES Before[MAX_OPEN];
    PUSBPORT_DEVICE Device;
    ULONG Round, Step, Refused = 0, Changed = 0, i;

    for (Round = 0; Round < Rounds; Round++)
    {
        Seed = Round + 1;
        BlockCount = 0;
        Prepare(Flags);
        for (Step = 0; Step < 150; Step++)
        {
            if (Step % 10 == 9)
                CheckSchedule(Name);
            if (OpenCount && (OpenCount == MAX_OPEN || !Random(4)))
            {
                ClosePipe(Random(OpenCount));
                continue;
            }
            for (i = 0; i < OpenCount; i++)
                Before[i] = *PROPERTIES(i);
            Device = Flags || Random(2) ? Slow[Flags ? 0 : Random(1 + Round % 2)] : Slower[Random(1 + Round % 2)];
            if (!Random(6))
                Device = HighSpeed;
            if (HasIso && Device->DeviceSpeed == UsbFullSpeed && !Random(3))
            {
                if (OpenIso(Device, Random(2) ? 0x81 : 0x02, 1 + Random(Random(4) ? 200 : 1023)))
                    continue;
                Refused++;
                for (i = 0; i < OpenCount; i++)
                    Changed += memcmp(&Before[i], PROPERTIES(i), sizeof(Before[i])) != 0;
                continue;
            }
            if (!OpenPipe(Device, Random(3) ? 0x81 : 0x02, Device->DeviceSpeed == UsbLowSpeed ? 1 + Random(8) : 1 + Random(64),
                          Device == HighSpeed ? 1 + Random(6) : 1 << Random(1 + Round % 6)))
            {
                Refused++;
                for (i = 0; i < OpenCount; i++)
                    Changed += memcmp(&Before[i], PROPERTIES(i), sizeof(Before[i])) != 0;
            }
        }
        CheckSchedule(Name);
        CloseAll(Name);
    }
    HOST_CHECK_MSG(Refused, "%s: no pipe is refused", Name);
    HOST_CHECK_MSG(!Changed, "%s: %u places have changed for a pipe that is refused", Name, (unsigned)Changed);
}

static VOID TestMany(VOID)
{
    TestRandom(0, 40, FALSE, "many pipes");
}

static VOID TestManyIso(VOID)
{
    TestRandom(0, 40, TRUE, "many isochronous pipes");
    TestRandom(USB_MINIPORT_FLAGS_USB2_DIRECT_FSLS, 20, TRUE, "isochronous pipes without translators");
}

/* A controller that has full speed ports of its own */
static VOID TestDirect(VOID)
{
    TestRandom(USB_MINIPORT_FLAGS_USB2_DIRECT_FSLS, 20, FALSE, "a controller without translators");
}

static VOID (*const Tests[])(VOID) =
{
    TestHighSpeedPlaces, TestHighSpeedLimit, TestFullSpeedPlaces, TestLowSpeedPlaces, TestLatePlaces, TestHeadset, TestIsoSizes, TestIsoLimit,
    TestBusTime, TestNoMemory, TestMany, TestManyIso, TestDirect
};

/* With a number only that test runs */
int main(int argc, char **argv)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    }
    return HOST_CHECK_DONE();
}
