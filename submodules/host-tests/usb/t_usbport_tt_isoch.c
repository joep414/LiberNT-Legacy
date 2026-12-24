/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Full-speed isochronous endpoints behind a high-speed hub get split transactions in the microframes of USB 2.0, 11.18.4
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usb2.c"
#include <hostrt.h>
#include <stdlib.h>

#define MINIPORT_ENDPOINT_SIZE 64

typedef struct _TEST_ENDPOINT
{
    USBPORT_ENDPOINT Endpoint;
    UCHAR Miniport[MINIPORT_ENDPOINT_SIZE];
    USB2_TT_ENDPOINT TtEndpoint;
    USBPORT_ENDPOINT_PROPERTIES Hardware;
    ULONG Rebalances;
} TEST_ENDPOINT;

typedef struct _ACCOUNTS
{
    ULONG TimeUsed[USB2_FRAMES][USB2_MICROFRAMES];
    ULONG NumStartSplits[USB2_FRAMES][USB2_MICROFRAMES];
    ULONG TimeCS[USB2_FRAMES][USB2_MICROFRAMES];
    ULONG FrameTime[USB2_FRAMES];
    PVOID First[USB2_FRAMES][2];
    ULONG Bandwidth[USB2_FRAMES];
    ULONG BusBandwidth[USB2_FRAMES];
} ACCOUNTS;

static USBPORT_DEVICE_EXTENSION Extension;
static USBPORT_MINIPORT_INTERFACE Interface;
static USB2_HC_EXTENSION Controller;
static USB2_TT_EXTENSION Hub;
static DEVICE_OBJECT Fdo;
static PUSB2_TT Tt;
static BOOLEAN Direct;

VOID NTAPI USBPORT_DumpingEndpointProperties(IN PUSBPORT_ENDPOINT_PROPERTIES EndpointProperties)
{
}

VOID NTAPI USBPORT_DumpingTtEndpoint(IN PUSB2_TT_ENDPOINT TtEndpoint)
{
}

#if DBG
PVOID USBPORT_AllocPoolWithTagDbg(POOL_TYPE Type, SIZE_T Size, ULONG Tag, PCSTR File, ULONG Line)
{
    return malloc(Size);
}

VOID USBPORT_FreePoolWithTagDbg(PVOID P, ULONG Tag, PCSTR File, ULONG Line)
{
    free(P);
}
#endif

static VOID NTAPI RebalanceEndpoint(PVOID MiniportExtension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID MiniportEndpoint)
{
    TEST_ENDPOINT *Endpoint = CONTAINING_RECORD(MiniportEndpoint, TEST_ENDPOINT, Miniport);

    Endpoint->Hardware = *Properties;
    Endpoint->Rebalances++;
}

static VOID Reset(BOOLEAN RootPort)
{
    ULONG i;

    memset(&Extension, 0, sizeof(Extension));
    memset(&Interface, 0, sizeof(Interface));
    memset(&Controller, 0, sizeof(Controller));
    memset(&Hub, 0, sizeof(Hub));
    Direct = RootPort;
    Fdo.DeviceExtension = &Extension;
    Extension.MiniPortInterface = &Interface;
    Extension.Usb2Extension = &Controller;
    Interface.Packet.MiniPortFlags = USB_MINIPORT_FLAGS_USB2 | (Direct ? USB_MINIPORT_FLAGS_USB2_DIRECT_FSLS : 0);
    Interface.Packet.RebalanceEndpoint = RebalanceEndpoint;
    USB2_InitController(&Controller);
    USB2_InitTT(&Controller, &Hub.Tt);
    Tt = Direct ? &Controller.HcTt : &Hub.Tt;
    Hub.BusBandwidth = TOTAL_USB11_BUS_BANDWIDTH;
    for (i = 0; i < USB2_FRAMES; i++)
    {
        Hub.Bandwidth[i] = Hub.BusBandwidth;
        Extension.Bandwidth[i] = TOTAL_USB20_BUS_BANDWIDTH;
    }
    USBPORT_UpdateAllocatedBwTt(&Hub);
}

static BOOLEAN Open(TEST_ENDPOINT *Endpoint, ULONG Type, USB_DEVICE_SPEED Speed, BOOLEAN Out, ULONG Bytes, ULONG Period)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->Endpoint.EndpointProperties;
    BOOLEAN Result;

    memset(Endpoint, 0, sizeof(*Endpoint));
    Endpoint->Endpoint.TtEndpoint = &Endpoint->TtEndpoint;
    Endpoint->Endpoint.TtExtension = Direct || Speed == UsbHighSpeed ? NULL : &Hub;
    Properties->TransferType = Type;
    Properties->DeviceSpeed = Speed;
    Properties->Direction = Out ? USBPORT_TRANSFER_DIRECTION_OUT : 0;
    Properties->MaxPacketSize = Properties->TotalMaxPacketSize = Bytes;
    Properties->TransactionPerMicroframe = 1;
    Properties->Period = Period;
    Result = USBPORT_AllocateBandwidthUSB2(&Fdo, &Endpoint->Endpoint);
    Endpoint->Hardware = *Properties;
    return Result;
}

static BOOLEAN OpenIso(TEST_ENDPOINT *Endpoint, BOOLEAN Out, ULONG Bytes)
{
    return Open(Endpoint, USBPORT_TRANSFER_TYPE_ISOCHRONOUS, UsbFullSpeed, Out, Bytes, ENDPOINT_INTERRUPT_1ms);
}

static BOOLEAN OpenInt(TEST_ENDPOINT *Endpoint, ULONG Bytes, ULONG Period)
{
    return Open(Endpoint, USBPORT_TRANSFER_TYPE_INTERRUPT, UsbFullSpeed, FALSE, Bytes, Period);
}

static VOID Close(TEST_ENDPOINT *Endpoint)
{
    USBPORT_FreeBandwidthUSB2(&Fdo, &Endpoint->Endpoint);
}

static VOID CheckMasks(const char *Name, TEST_ENDPOINT *Endpoint, UCHAR Start, UCHAR Complete)
{
    HOST_CHECK_MSG(Endpoint->Hardware.InterruptScheduleMask == Start && Endpoint->Hardware.SplitCompletionMask == Complete,
                   "%s: start splits %02x and complete splits %02x instead of %02x and %02x", Name,
                   Endpoint->Hardware.InterruptScheduleMask, Endpoint->Hardware.SplitCompletionMask, Start, Complete);
}

static VOID Take(ACCOUNTS *Accounts)
{
    ULONG i;

    memset(Accounts, 0, sizeof(*Accounts));
    memcpy(Accounts->TimeUsed, Controller.TimeUsed, sizeof(Accounts->TimeUsed));
    memcpy(Accounts->NumStartSplits, Tt->NumStartSplits, sizeof(Accounts->NumStartSplits));
    memcpy(Accounts->TimeCS, Tt->TimeCS, sizeof(Accounts->TimeCS));
    memcpy(Accounts->Bandwidth, Hub.Bandwidth, sizeof(Accounts->Bandwidth));
    memcpy(Accounts->BusBandwidth, Extension.Bandwidth, sizeof(Accounts->BusBandwidth));
    for (i = 0; i < USB2_FRAMES; i++)
    {
        Accounts->FrameTime[i] = Tt->FrameBudget[i].TimeUsed;
        Accounts->First[i][0] = Tt->FrameBudget[i].IsoEndpoint->NextTtEndpoint;
        Accounts->First[i][1] = Tt->FrameBudget[i].IntEndpoint->NextTtEndpoint;
    }
}

static VOID CheckAccounts(const char *Name, const ACCOUNTS *Before)
{
    static ACCOUNTS Now;

    Take(&Now);
    HOST_CHECK_MSG(!memcmp(Now.TimeUsed, Before->TimeUsed, sizeof(Now.TimeUsed)), "%s: high-speed bus time is lost or gained", Name);
    HOST_CHECK_MSG(!memcmp(Now.NumStartSplits, Before->NumStartSplits, sizeof(Now.NumStartSplits)), "%s: start splits leak", Name);
    HOST_CHECK_MSG(!memcmp(Now.TimeCS, Before->TimeCS, sizeof(Now.TimeCS)), "%s: complete split time leaks", Name);
    HOST_CHECK_MSG(!memcmp(Now.FrameTime, Before->FrameTime, sizeof(Now.FrameTime)), "%s: full-speed bus time leaks", Name);
    HOST_CHECK_MSG(!memcmp(Now.First, Before->First, sizeof(Now.First)), "%s: the endpoint stays in the schedule", Name);
    HOST_CHECK_MSG(!memcmp(Now.Bandwidth, Before->Bandwidth, sizeof(Now.Bandwidth)), "%s: hub bandwidth leaks", Name);
    HOST_CHECK_MSG(!memcmp(Now.BusBandwidth, Before->BusBandwidth, sizeof(Now.BusBandwidth)), "%s: bus bandwidth leaks", Name);
}

/* A headset: volume buttons, speakers and a microphone behind one transaction translator */
static VOID TestHeadset(BOOLEAN RootPort)
{
    static TEST_ENDPOINT Buttons, Speakers, Microphone;
    static ACCOUNTS Empty, WithButtons, WithSpeakers;

    Reset(RootPort);
    Take(&Empty);
    HOST_CHECK(OpenInt(&Buttons, 8, ENDPOINT_INTERRUPT_8ms));
    CheckMasks("buttons alone", &Buttons, 0x01, 0x1C);
    Take(&WithButtons);

    HOST_CHECK_MSG(OpenIso(&Speakers, TRUE, 192), "speakers: no bandwidth");
    if (!Speakers.TtEndpoint.CalcBusTime)
        return;
    CheckMasks("speakers", &Speakers, 0x03, 0x00);
    HOST_CHECK_MSG(Buttons.Rebalances == 1, "speakers: the buttons move %u times", Buttons.Rebalances);
    CheckMasks("buttons after the speakers", &Buttons, 0x02, 0x38);
    Take(&WithSpeakers);

    HOST_CHECK_MSG(OpenIso(&Microphone, FALSE, 96), "microphone: no bandwidth");
    CheckMasks("microphone", &Microphone, 0x02, 0x38);
    CheckMasks("speakers with the microphone", &Speakers, 0x03, 0x00);
    HOST_CHECK(Speakers.Rebalances == 0);

    Close(&Microphone);
    CheckAccounts("microphone closed", &WithSpeakers);
    Close(&Speakers);
    CheckAccounts("speakers closed", &WithButtons);
    CheckMasks("buttons alone again", &Buttons, 0x01, 0x1C);

    HOST_CHECK(OpenIso(&Speakers, TRUE, 192));
    HOST_CHECK(OpenIso(&Microphone, FALSE, 96));
    Close(&Speakers);
    CheckMasks("microphone after the speakers closed", &Microphone, 0x01, 0x1C);
    HOST_CHECK(Microphone.Rebalances == 1);
    Close(&Microphone);
    CheckAccounts("both closed", &WithButtons);
    Close(&Buttons);
    CheckAccounts("all closed", &Empty);
}

/* 188 bytes at most go in a start split, and a packet comes in from the second microframe after its start split on */
static VOID TestSizes(VOID)
{
    static TEST_ENDPOINT Endpoint;
    static ACCOUNTS Empty;
    ULONG Bytes, Splits, Last, Needed;

    Reset(FALSE);
    Take(&Empty);
    for (Bytes = 0; Bytes <= 1023; Bytes++)
    {
        HOST_CHECK_MSG(OpenIso(&Endpoint, TRUE, Bytes), "OUT %u: no bandwidth", Bytes);
        if (!Endpoint.TtEndpoint.CalcBusTime)
            return;
        Splits = Bytes ? (Bytes + 187) / 188 : 1;
        HOST_CHECK_MSG(Endpoint.Hardware.InterruptScheduleMask == (1 << Splits) - 1, "OUT %u: start splits %02x", Bytes,
                       Endpoint.Hardware.InterruptScheduleMask);
        HOST_CHECK(Endpoint.Hardware.SplitCompletionMask == 0);
        HOST_CHECK(Endpoint.Hardware.Period == ENDPOINT_INTERRUPT_1ms);
        Close(&Endpoint);
        CheckAccounts("OUT", &Empty);

        HOST_CHECK_MSG(OpenIso(&Endpoint, FALSE, Bytes), "IN %u: no bandwidth", Bytes);
        HOST_CHECK(Endpoint.Hardware.InterruptScheduleMask == 0x01);
        Last = (Endpoint.TtEndpoint.StartTime + Bytes + 9) / 188;
        Needed = ((1 << (Last + 1)) - 1) << 2;
        HOST_CHECK_MSG((Endpoint.Hardware.SplitCompletionMask & Needed) == Needed && !(Endpoint.Hardware.SplitCompletionMask & 0x03),
                       "IN %u: complete splits %02x without %02x", Bytes, Endpoint.Hardware.SplitCompletionMask, Needed);
        HOST_CHECK_MSG(Last > 3 || Endpoint.Hardware.SplitCompletionMask == (Needed | Needed << 1 | Needed << 2),
                       "IN %u: complete splits %02x miss the late ones", Bytes, Endpoint.Hardware.SplitCompletionMask);
        Close(&Endpoint);
        CheckAccounts("IN", &Empty);
    }
}

static VOID TestRefused(VOID)
{
    static TEST_ENDPOINT Large, Extra, Small[40];
    static ACCOUNTS Before;
    ULONG i, Count, StartTime;

    Reset(FALSE);
    HOST_CHECK(OpenIso(&Large, TRUE, 1023));
    Take(&Before);
    HOST_CHECK_MSG(!OpenIso(&Extra, TRUE, 1023), "two endpoints of 1023 bytes share a frame of 1500");
    CheckAccounts("refused behind an isochronous endpoint", &Before);
    Close(&Large);

    /* No room is left after the interrupt endpoints of every frame */
    for (Count = 0; Count < RTL_NUMBER_OF(Small) && OpenInt(&Small[Count], 64, ENDPOINT_INTERRUPT_1ms); Count++);
    HOST_CHECK(Count > 1);
    StartTime = Small[Count - 1].TtEndpoint.StartTime;
    Take(&Before);
    HOST_CHECK_MSG(!OpenIso(&Extra, TRUE, 192), "the frame is full of interrupt endpoints");
    CheckAccounts("refused in front of interrupt endpoints", &Before);
    HOST_CHECK(Small[Count - 1].TtEndpoint.StartTime == StartTime);
    for (i = 0; i < Count; i++)
        HOST_CHECK_MSG(Small[i].Rebalances == 0, "refused: interrupt endpoint %u moved", i);

    /* The endpoints that move have to fit in the list of the ones the controller is told about */
    Reset(FALSE);
    for (Count = 0; Count < RTL_NUMBER_OF(Small) && OpenInt(&Small[Count], 1, ENDPOINT_INTERRUPT_32ms); Count++);
    HOST_CHECK(Count == RTL_NUMBER_OF(Small));
    Take(&Before);
    HOST_CHECK_MSG(!OpenIso(&Extra, TRUE, 192), "more endpoints move than usbport can tell the controller about");
    CheckAccounts("refused with many endpoints", &Before);
    for (i = 0; i < Count; i++)
        HOST_CHECK_MSG(Small[i].Rebalances == 0, "refused with many endpoints: endpoint %u moved", i);
}

/* An interrupt endpoint that ends up late in the frame has its complete splits in the next one, so it is polled in every frame */
static VOID TestPromoted(BOOLEAN RootPort)
{
    static TEST_ENDPOINT Buttons, Camera;

    Reset(RootPort);
    HOST_CHECK(OpenInt(&Buttons, 8, ENDPOINT_INTERRUPT_8ms));
    HOST_CHECK_MSG(OpenIso(&Camera, FALSE, 800), "camera: no bandwidth");
    if (!Camera.TtEndpoint.CalcBusTime)
        return;
    HOST_CHECK(Buttons.Rebalances == 1);
    HOST_CHECK_MSG(Buttons.Hardware.Period == ENDPOINT_INTERRUPT_1ms, "a late endpoint keeps a period of %u", Buttons.Hardware.Period);
    CheckMasks("buttons after the camera", &Buttons, 0x10, 0xC1);
    Close(&Camera);
    Close(&Buttons);
    if (!RootPort)
        HOST_CHECK_MSG(Hub.MaxBandwidth == 0, "promoted: %u of the hub bandwidth stays used", Hub.MaxBandwidth);
}

/* The frame has no room for every endpoint that would have to be polled in each frame, so all of them keep their period */
static VOID TestNotPromoted(VOID)
{
    static TEST_ENDPOINT Camera, Small[8];
    static ACCOUNTS Empty;
    ULONG i;

    Reset(FALSE);
    Take(&Empty);
    for (i = 0; i < RTL_NUMBER_OF(Small); i++)
        HOST_CHECK(OpenInt(&Small[i], 64, ENDPOINT_INTERRUPT_8ms));
    HOST_CHECK_MSG(!OpenIso(&Camera, FALSE, 800), "not promoted: the endpoints of every frame do not fit");
    for (i = 0; i < RTL_NUMBER_OF(Small); i++)
    {
        HOST_CHECK_MSG(Small[i].Hardware.Period == ENDPOINT_INTERRUPT_8ms && Small[i].TtEndpoint.Period == ENDPOINT_INTERRUPT_8ms &&
                       Small[i].TtEndpoint.CalcBusTime, "not promoted: endpoint %u has a period of %u, %u on the bus", i,
                       Small[i].Hardware.Period, Small[i].TtEndpoint.Period);
        CheckMasks("not promoted", &Small[i], 0x01, 0x1C);
    }
    for (i = 0; i < RTL_NUMBER_OF(Small); i++)
        Close(&Small[i]);
    CheckAccounts("not promoted", &Empty);
}

static VOID TestHighSpeed(VOID)
{
    static TEST_ENDPOINT Endpoints[16];
    static ACCOUNTS Empty, Before;
    ULONG i, Period, Count, Used;

    for (Period = 1; Period <= 32; Period *= 2)
    {
        Reset(FALSE);
        Take(&Empty);
        for (i = 0, Used = 0; i < 8; i++)
        {
            HOST_CHECK(Open(&Endpoints[i], USBPORT_TRANSFER_TYPE_ISOCHRONOUS, UsbHighSpeed, TRUE, 196, Period));
            Used |= Endpoints[i].Hardware.InterruptScheduleMask;
        }
        HOST_CHECK_MSG(Used == (1u << min(Period, 8)) - 1, "period %u: the endpoints use microframes %02x", Period, Used);
        for (i = 0; i < 8; i++)
            Close(&Endpoints[i]);
        CheckAccounts("high speed", &Empty);
    }

    Reset(FALSE);
    Take(&Empty);
    for (Count = 0; Count < RTL_NUMBER_OF(Endpoints); Count++)
    {
        Take(&Before);
        if (!Open(&Endpoints[Count], USBPORT_TRANSFER_TYPE_ISOCHRONOUS, UsbHighSpeed, TRUE, 1024, 1))
            break;
    }
    HOST_CHECK_MSG(Count == USB2_MAX_MICROFRAME_ALLOCATION / (1024 + 1024 / 16 + 138), "%u packets of 1024 bytes fit in a microframe", Count);
    CheckAccounts("high speed refused", &Before);
    while (Count--)
        Close(&Endpoints[Count]);
    CheckAccounts("high speed closed", &Empty);
}

int main(void)
{
    TestHeadset(FALSE);
    TestHeadset(TRUE);
    TestSizes();
    TestRefused();
    TestPromoted(FALSE);
    TestPromoted(TRUE);
    TestNotPromoted();
    TestHighSpeed();
    return HOST_CHECK_DONE();
}
