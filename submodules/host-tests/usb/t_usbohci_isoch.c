/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An OHCI controller sends and receives the packets of isochronous transfers in consecutive frames
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbohci/usbohci.c"
#include <hostrt.h>

#define EP_PA       0x00100000
#define DATA_PA     0x00200000
#define PACKETS     20
#define TRANSFERS   4
#define EP_BYTES    PORT_BUFFER_LENGTH(sizeof(OHCI_HCD_ED) + OHCI_MAX_ISO_TD_COUNT * sizeof(OHCI_HCD_TD))

/* USBPORT_AllocateCommonBuffer gives the endpoint all of the pages but its header, 40 bytes on i386 */
#define PORT_BUFFER_LENGTH(Bytes) (ROUND_TO_PAGES((Bytes) + 40) - 40)

typedef struct _TEST_TRANSFER
{
    USBPORT_TRANSFER_PARAMETERS Parameters;
    OHCI_TRANSFER Miniport;
    union
    {
        USBPORT_ISO_BLOCK Block;
        UCHAR BlockBytes[USBPORT_ISO_BLOCK_SIZE(PACKETS)];
    };
    union
    {
        USBPORT_SCATTER_GATHER_LIST Sg;
        UCHAR SgBytes[sizeof(USBPORT_SCATTER_GATHER_LIST) + 8 * sizeof(USBPORT_SCATTER_GATHER_ELEMENT)];
    };
    ULONG Completed;
    ULONG Length;
} TEST_TRANSFER;

static DECLSPEC_ALIGN(4096) UCHAR EndpointBuffer[EP_BYTES];
static OHCI_HC_RESOURCES Resources;
static OHCI_EXTENSION Extension;
static OHCI_ENDPOINT Endpoint;
static TEST_TRANSFER Transfers[TRANSFERS];
static ULONG CompletedCount;

/* What the controller did in each frame */
static ULONG Frame;
static ULONG SentAddress[256], SentLength[256], SentCount[256];
static ULONG ReceiveLength, ReceiveCondition;

NTSTATUS NTAPI USBPORT_RegisterUSBPortDriver(PDRIVER_OBJECT DriverObject, ULONG Version, PUSBPORT_REGISTRATION_PACKET Packet)
{
    return STATUS_SUCCESS;
}

static PVOID NTAPI MapAddress(ULONG Address, PVOID MiniportExtension, PVOID MiniportEndpoint)
{
    return EndpointBuffer + (Address - EP_PA);
}

static VOID NTAPI CompleteTransfer(PVOID MiniportExtension, PVOID MiniportEndpoint, PVOID Parameters, USBD_STATUS Status, ULONG Length)
{
    HOST_CHECK_MSG(0, "an isochronous transfer completed as another kind");
}

static ULONG NTAPI CompleteIsoTransfer(PVOID MiniportExtension, PVOID MiniportEndpoint, PVOID Parameters, ULONG Length)
{
    TEST_TRANSFER *Transfer = CONTAINING_RECORD(Parameters, TEST_TRANSFER, Parameters);

    Transfer->Completed = ++CompletedCount;
    Transfer->Length = Length;
    return Length;
}

static VOID Reset(BOOLEAN Input)
{
    static DRIVER_OBJECT DriverObject;
    static UNICODE_STRING Path;
    USBPORT_ENDPOINT_PROPERTIES Properties;
    USBPORT_ENDPOINT_REQUIREMENTS Requirements;

    memset(&Extension, 0, sizeof(Extension));
    memset(&Resources, 0, sizeof(Resources));
    memset(&Endpoint, 0, sizeof(Endpoint));
    memset(Transfers, 0, sizeof(Transfers));
    memset(SentCount, 0, sizeof(SentCount));
    memset(SentLength, 0, sizeof(SentLength));
    CompletedCount = 0;
    ReceiveCondition = OHCI_TD_CONDITION_NO_ERROR;
    DriverEntry(&DriverObject, &Path);
    RegPacket.UsbPortGetMappedVirtualAddress = MapAddress;
    RegPacket.UsbPortCompleteTransfer = CompleteTransfer;
    RegPacket.UsbPortCompleteIsoTransfer = CompleteIsoTransfer;

    Extension.HcResourcesVA = &Resources;
    Extension.IntStaticED[0].HwED = &Resources.InterrruptHeadED[0];
    Extension.IntStaticED[0].pNextED = &Resources.InterrruptHeadED[0].NextED;
    Extension.IntStaticED[0].Type = OHCI_STATIC_ED_TYPE_INTERRUPT;
    InitializeListHead(&Extension.IntStaticED[0].Link);
    Frame = 100;
    Resources.HcHCCA.FrameNumber = (USHORT)Frame;

    memset(&Properties, 0, sizeof(Properties));
    Properties.TransferType = USBPORT_TRANSFER_TYPE_ISOCHRONOUS;
    Properties.DeviceSpeed = UsbFullSpeed;
    Properties.DeviceAddress = 5;
    Properties.EndpointAddress = 1;
    Properties.Direction = Input ? 0 : USBPORT_TRANSFER_DIRECTION_OUT;
    Properties.Period = ENDPOINT_INTERRUPT_1ms;
    Properties.TotalMaxPacketSize = Properties.MaxPacketSize = 1023;
    RegPacket.QueryEndpointRequirements(&Extension, &Properties, &Requirements);
    HOST_CHECK(PORT_BUFFER_LENGTH(Requirements.HeaderBufferSize) <= sizeof(EndpointBuffer));
    Properties.BufferVA = (ULONG_PTR)EndpointBuffer;
    Properties.BufferPA = EP_PA;
    Properties.BufferLength = PORT_BUFFER_LENGTH(Requirements.HeaderBufferSize);
    HOST_CHECK_MSG(RegPacket.OpenEndpoint(&Extension, &Properties, &Endpoint) == MP_STATUS_SUCCESS, "the endpoint does not open");
}

/* Pages of a buffer that follow each other for the program are apart in memory */
static ULONG DataAddress(ULONG Index, ULONG Offset)
{
    return DATA_PA + Index * 0x100000 + (Offset >> PAGE_SHIFT) * 3 * PAGE_SIZE + (Offset & (PAGE_SIZE - 1));
}

static MPSTATUS SubmitAt(ULONG Index, ULONG Packets, ULONG Bytes, ULONG FirstOffset, ULONG Flags)
{
    TEST_TRANSFER *Transfer = &Transfers[Index];
    ULONG i, Done, Part;

    Transfer->Parameters.TransferBufferLength = Packets * Bytes;
    Transfer->Parameters.TransferFlags = Flags;
    Transfer->Block.NumberOfPackets = Packets;
    Transfer->Block.TransferFlags = Transfer->Parameters.TransferFlags;
    Transfer->Block.SgList = &Transfer->Sg;
    for (i = 0; i < Packets; i++)
    {
        Transfer->Block.Packets[i].Offset = i * Bytes;
        Transfer->Block.Packets[i].Length = Bytes;
        Transfer->Block.Packets[i].Status = USBD_STATUS_ISO_NOT_ACCESSED_BY_HW;
    }
    for (i = 0, Done = 0; Done < Packets * Bytes; i++, Done += Part)
    {
        Part = min(PAGE_SIZE - ((FirstOffset + Done) & (PAGE_SIZE - 1)), Packets * Bytes - Done);
        Transfer->Sg.SgElement[i].SgPhysicalAddress.QuadPart = DataAddress(Index, FirstOffset + Done);
        Transfer->Sg.SgElement[i].SgTransferLength = Part;
        Transfer->Sg.SgElement[i].SgOffset = Done;
    }
    Transfer->Sg.SgElementCount = i;
    return RegPacket.SubmitIsoTransfer(&Extension, &Endpoint, &Transfer->Parameters, &Transfer->Miniport, &Transfer->Block);
}

static MPSTATUS Submit(ULONG Index, ULONG Packets, ULONG Bytes, ULONG FirstOffset, BOOLEAN Input)
{
    return SubmitAt(Index, Packets, Bytes, FirstOffset, USBD_START_ISO_TRANSFER_ASAP | (Input ? USBD_TRANSFER_DIRECTION_IN : 0));
}

/* One frame of the controller for an isochronous endpoint, as the OpenHCI specification has it in 4.3.2 */
static VOID RunFrame(VOID)
{
    POHCI_ENDPOINT_DESCRIPTOR ED = &((POHCI_HCD_ED)EndpointBuffer)->HwED;
    POHCI_ISO_TRANSFER_DESCRIPTOR TD;
    ULONG Start, End, Relative, Address, Length;
    USHORT Word;

    Resources.HcHCCA.FrameNumber = (USHORT)++Frame;
    if (ED->EndpointControl.sKip || (ED->HeadPointer & OHCI_ED_HEAD_POINTER_MASK) == ED->TailPointer)
        return;
    HOST_CHECK(ED->EndpointControl.Format == OHCI_ENDPOINT_ISOCHRONOUS_FORMAT);
    TD = MapAddress(ED->HeadPointer & OHCI_ED_HEAD_POINTER_MASK, NULL, NULL);
    Relative = (USHORT)(Frame - TD->Control.StartingFrame);
    if (Relative & 0x8000)
        return;
    if (Relative <= TD->Control.FrameCount)
    {
        Word = TD->Offset[Relative];
        HOST_CHECK_MSG((Word & 0xE000) == 0xE000, "a packet is not marked as not accessed");
        Start = Word & 0x1FFF;
        if (Relative < TD->Control.FrameCount)
            End = (TD->Offset[Relative + 1] & 0x1FFF);
        else
            End = (TD->BufferEnd & 0xFFF) + 1 + ((TD->BufferEnd & ~0xFFF) != (TD->BufferPage0 & ~0xFFF) ? 0x1000 : 0);
        HOST_CHECK_MSG(End >= Start, "a packet ends before it starts");
        Address = (Start & 0x1000 ? TD->BufferEnd & ~0xFFF : TD->BufferPage0 & ~0xFFF) | (Start & 0xFFF);
        Length = End - Start;
        SentAddress[Frame] = Address;
        SentLength[Frame] = Length;
        SentCount[Frame]++;
        TD->Offset[Relative] = (USHORT)(ReceiveCondition << 12 | (ED->EndpointControl.Direction == OHCI_ED_DATA_FLOW_DIRECTION_IN ? ReceiveLength : 0));
    }
    if (Relative >= TD->Control.FrameCount)
    {
        TD->Control.ConditionCode = Relative > TD->Control.FrameCount ? OHCI_TD_CONDITION_DATA_OVERRUN : OHCI_TD_CONDITION_NO_ERROR;
        ED->HeadPointer = TD->NextTD;
    }
}

static VOID RunFrames(ULONG Count)
{
    while (Count--)
    {
        RunFrame();
        RegPacket.PollEndpoint(&Extension, &Endpoint);
    }
}

static VOID CheckSent(const char *Name, ULONG First, ULONG Index, ULONG Packets, ULONG Bytes, ULONG FirstOffset)
{
    ULONG i;

    for (i = 0; i < Packets; i++)
    {
        HOST_CHECK_MSG(SentCount[First + i] == 1, "%s: packet %u of transfer %u has no frame of its own", Name, i, Index);
        HOST_CHECK_MSG(SentAddress[First + i] == DataAddress(Index, FirstOffset + i * Bytes) && SentLength[First + i] == Bytes,
                       "%s: packet %u of transfer %u is %u bytes at %x", Name, i, Index, SentLength[First + i], SentAddress[First + i]);
        HOST_CHECK_MSG(Transfers[Index].Block.Packets[i].Status == USBD_STATUS_SUCCESS, "%s: packet %u of transfer %u has status %x",
                       Name, i, Index, Transfers[Index].Block.Packets[i].Status);
    }
}

static VOID TestStream(const char *Name, ULONG Packets, ULONG Bytes, ULONG FirstOffset)
{
    ULONG i, First;

    Reset(FALSE);
    for (i = 0; i < TRANSFERS; i++)
        HOST_CHECK_MSG(Submit(i, Packets, Bytes, FirstOffset, FALSE) == MP_STATUS_SUCCESS, "%s: transfer %u is refused", Name, i);
    First = Transfers[0].Block.StartFrame;
    HOST_CHECK_MSG(First > 100, "%s: the first transfer starts in the past", Name);
    RunFrames(First + TRANSFERS * Packets - 100);
    for (i = 0; i < TRANSFERS; i++)
    {
        HOST_CHECK_MSG(Transfers[i].Block.StartFrame == First + i * Packets, "%s: transfer %u does not follow the one before it", Name, i);
        HOST_CHECK_MSG(Transfers[i].Completed == i + 1, "%s: transfer %u did not complete in its turn", Name, i);
        HOST_CHECK_MSG(Transfers[i].Length == Packets * Bytes, "%s: transfer %u sent %u bytes", Name, i, Transfers[i].Length);
        CheckSent(Name, First + i * Packets, i, Packets, Bytes, FirstOffset);
    }
}

static VOID TestInput(VOID)
{
    ULONG i;

    Reset(TRUE);
    ReceiveLength = 90;
    ReceiveCondition = OHCI_TD_CONDITION_DATA_UNDERRUN;
    HOST_CHECK(Submit(0, 5, 100, 0, TRUE) == MP_STATUS_SUCCESS);
    RunFrames(10);
    HOST_CHECK_MSG(Transfers[0].Completed && Transfers[0].Length == 450, "short packets: %u bytes came in", Transfers[0].Length);
    for (i = 0; i < 5; i++)
    {
        HOST_CHECK_MSG(Transfers[0].Block.Packets[i].Status == USBD_STATUS_SUCCESS && Transfers[0].Block.Packets[i].ActualLength == 90,
                       "short packet %u: status %x", i, Transfers[0].Block.Packets[i].Status);
    }

    Reset(TRUE);
    ReceiveLength = 0;
    ReceiveCondition = OHCI_TD_CONDITION_CRC_ERROR;
    HOST_CHECK(Submit(0, 5, 100, 0, TRUE) == MP_STATUS_SUCCESS);
    RunFrames(10);
    HOST_CHECK_MSG(Transfers[0].Completed && Transfers[0].Length == 0, "damaged packets still complete the transfer");
    HOST_CHECK_MSG(Transfers[0].Block.Packets[2].Status == USBD_STATUS_CRC, "a damaged packet has status %x", Transfers[0].Block.Packets[2].Status);
}

/* A stream that ran dry starts again after the current frame, not where it left off */
static VOID TestUnderrun(VOID)
{
    Reset(FALSE);
    HOST_CHECK(Submit(0, 5, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    RunFrames(40);
    HOST_CHECK(Submit(1, 5, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    HOST_CHECK_MSG(Transfers[1].Block.StartFrame > Frame, "after a pause: the transfer starts in the past");
    RunFrames(10);
    HOST_CHECK_MSG(Transfers[1].Completed == 2, "after a pause: the transfer does not complete");
    CheckSent("after a pause", Transfers[1].Block.StartFrame, 1, 5, 192, 0);
}

static VOID TestFull(VOID)
{
    ULONG i;
    MPSTATUS Status = MP_STATUS_SUCCESS;

    /* Packets of this size take one descriptor for every few of them */
    Reset(FALSE);
    for (i = 0; i < 100 && Status == MP_STATUS_SUCCESS; i++)
        Status = Submit(0, PACKETS, 1000, 0, FALSE);
    HOST_CHECK_MSG(Status == MP_STATUS_NO_RESOURCES, "a full endpoint answers %x", Status);
}

static VOID TestAbort(ULONG Which)
{
    ULONG i, Length = 0, First, Expected;

    Reset(FALSE);
    for (i = 0; i < 3; i++)
        HOST_CHECK(Submit(i, 5, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    First = Transfers[0].Block.StartFrame;
    RegPacket.SetEndpointState(&Extension, &Endpoint, USBPORT_ENDPOINT_PAUSED);
    RegPacket.AbortTransfer(&Extension, &Endpoint, &Transfers[Which].Miniport, &Length);
    ((POHCI_HCD_ED)EndpointBuffer)->HwED.EndpointControl.sKip = 0;
    HOST_CHECK(Length == 0);
    HOST_CHECK(Transfers[Which].Block.Packets[0].Status == USBD_STATUS_ISO_NOT_ACCESSED_BY_HW);

    /* usbport may free it now */
    memset(&Transfers[Which].Miniport, 0xCC, sizeof(Transfers[Which].Miniport));
    RunFrames(25);
    for (i = 0, Expected = 0; i < 3; i++)
    {
        if (i == Which)
        {
            HOST_CHECK_MSG(!Transfers[i].Completed && SentCount[First + 5 * i] == 0, "abort of transfer %u: the controller still sends it", Which);
            continue;
        }
        HOST_CHECK_MSG(Transfers[i].Completed == ++Expected, "abort of transfer %u: transfer %u does not complete", Which, i);
        CheckSent("abort", First + 5 * i, i, 5, 192, 0);
    }
}

/* The controller is done with the first transfer and in the middle of the second when the second is aborted */
static VOID TestAbortInProgress(VOID)
{
    ULONG i, Length = 0, First;

    Reset(FALSE);
    for (i = 0; i < 3; i++)
        HOST_CHECK(Submit(i, 10, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    First = Transfers[0].Block.StartFrame;
    while (Frame < First + 18)
        RunFrame();
    RegPacket.SetEndpointState(&Extension, &Endpoint, USBPORT_ENDPOINT_PAUSED);
    RegPacket.AbortTransfer(&Extension, &Endpoint, &Transfers[1].Miniport, &Length);
    ((POHCI_HCD_ED)EndpointBuffer)->HwED.EndpointControl.sKip = 0;
    HOST_CHECK_MSG(Length == 9 * 192, "abort in progress: %u bytes were sent", Length);
    memset(&Transfers[1].Miniport, 0xCC, sizeof(Transfers[1].Miniport));
    RunFrames(20);
    HOST_CHECK_MSG(Transfers[0].Completed == 1, "abort in progress: the transfer before it does not complete");
    HOST_CHECK(!Transfers[1].Completed);
    HOST_CHECK_MSG(Transfers[2].Completed == 2, "abort in progress: the transfer after it does not complete");
    CheckSent("abort in progress", First, 0, 10, 192, 0);
    CheckSent("abort in progress", First + 20, 2, 10, 192, 0);
}

static VOID TestEmptyPackets(VOID)
{
    ULONG First;

    Reset(FALSE);
    HOST_CHECK(Submit(0, 3, 0, 0, FALSE) == MP_STATUS_SUCCESS);
    First = Transfers[0].Block.StartFrame;
    RunFrames(10);
    HOST_CHECK(Transfers[0].Completed && Transfers[0].Length == 0);
    HOST_CHECK(SentCount[First] == 1 && SentCount[First + 1] == 1 && SentCount[First + 2] == 1);
    HOST_CHECK(SentLength[First] == 0 && SentLength[First + 1] == 0 && SentLength[First + 2] == 0);
}

static VOID TestStartFrame(VOID)
{
    Reset(FALSE);
    Transfers[0].Block.StartFrame = Frame + 20;
    HOST_CHECK(SubmitAt(0, 5, 192, 0, 0) == MP_STATUS_SUCCESS);
    HOST_CHECK(Transfers[0].Block.StartFrame == Frame + 20);
    Transfers[1].Block.StartFrame = Frame + 10;
    HOST_CHECK_MSG(SubmitAt(1, 5, 192, 0, 0) == MP_STATUS_FAILURE, "a transfer before the ones queued is taken");
    Transfers[1].Block.StartFrame = Frame;
    HOST_CHECK_MSG(SubmitAt(1, 5, 192, 0, 0) == MP_STATUS_FAILURE, "a transfer in the past is taken");
    Transfers[1].Block.StartFrame = Frame + 5000;
    HOST_CHECK_MSG(SubmitAt(1, 5, 192, 0, 0) == MP_STATUS_FAILURE, "a transfer too far ahead is taken");
    RunFrames(30);
    CheckSent("start frame", 120, 0, 5, 192, 0);
}

int main(void)
{
    Reset(FALSE);
    HOST_CHECK_MSG(RegPacket.SubmitIsoTransfer != NULL, "the miniport takes no isochronous transfers, so usbport refuses their endpoints");
    if (RegPacket.SubmitIsoTransfer != NULL)
    {
        TestStream("sound", 5, 192, 0);
        TestStream("more frames than one descriptor has", 20, 192, 0);
        TestStream("packets across pages", 10, 1000, 3900);
        TestInput();
        TestUnderrun();
        TestFull();
        TestAbort(0);
        TestAbort(1);
        TestAbort(2);
        TestAbortInProgress();
        TestEmptyPackets();
        TestStartFrame();
    }
    return HOST_CHECK_DONE();
}
