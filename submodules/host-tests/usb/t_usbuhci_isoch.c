/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A UHCI controller sends and receives the packets of isochronous transfers in consecutive frames
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

static USHORT TestReadPort(PUSHORT Port);
static VOID TestWritePort(PUSHORT Port, USHORT Value);
#undef READ_PORT_USHORT
#undef WRITE_PORT_USHORT
#define READ_PORT_USHORT(Port) TestReadPort((PUSHORT)(Port))
#define WRITE_PORT_USHORT(Port, Value) TestWritePort((PUSHORT)(Port), (Value))

#include "drivers/usb/usbuhci/usbuhci.c"
#include <hostrt.h>
#include <sys/wait.h>
#include <unistd.h>

#define HC_PA       0x00080000
#define EP_PA       0x00100000
#define EP_STRIDE   0x00100000
#define DATA_PA     0x01000000
#define DATA_STRIDE 0x00100000
#define DATA_BYTES  0x10000
#define ENDPOINTS   2
#define TRANSFERS   4
#define PACKETS     64
#define EP_BYTES    0x20000
#define FRAMES      8192

/* USBPORT_AllocateCommonBuffer gives the endpoint all of the pages but its header, 40 bytes on i386 */
#define PORT_BUFFER_LENGTH(Bytes) (ROUND_TO_PAGES((Bytes) + 40) - 40)

typedef struct _TEST_TRANSFER
{
    USBPORT_TRANSFER_PARAMETERS Parameters;
    UHCI_TRANSFER Miniport;
    union
    {
        USBPORT_ISO_BLOCK Block;
        UCHAR BlockBytes[USBPORT_ISO_BLOCK_SIZE(PACKETS)];
    };
    union
    {
        USBPORT_SCATTER_GATHER_LIST Sg;
        UCHAR SgBytes[sizeof(USBPORT_SCATTER_GATHER_LIST) + 20 * sizeof(USBPORT_SCATTER_GATHER_ELEMENT)];
    };
    ULONG Completed;
    ULONG Length;
} TEST_TRANSFER;

typedef struct _TEST_ENDPOINT
{
    UHCI_ENDPOINT Miniport;
    TEST_TRANSFER Transfers[TRANSFERS];
    ULONG SentCount[FRAMES];
    ULONG SentLength[FRAMES];
    UCHAR SentFirst[FRAMES], SentLast[FRAMES];
} TEST_ENDPOINT;

static DECLSPEC_ALIGN(4096) UCHAR EndpointBuffer[ENDPOINTS][EP_BYTES];
static DECLSPEC_ALIGN(4096) UHCI_HC_RESOURCES Resources;
static DECLSPEC_ALIGN(4096) UCHAR Data[ENDPOINTS * TRANSFERS][DATA_BYTES + PAGE_SIZE];
static ULONG CleanFrameList[UHCI_FRAME_LIST_MAX_ENTRIES];
static UHCI_HW_REGISTERS Registers;
static UHCI_EXTENSION Extension;
static TEST_ENDPOINT Endpoints[ENDPOINTS];
static ULONG CompletedCount, Frame, ReceiveLength, SendStatus;
static BOOLEAN WrapAfterRead;

NTSTATUS NTAPI USBPORT_RegisterUSBPortDriver(PDRIVER_OBJECT DriverObject, ULONG Version, PUSBPORT_REGISTRATION_PACKET Packet)
{
    return STATUS_SUCCESS;
}

static USHORT TestReadPort(PUSHORT Port)
{
    USHORT Value = *Port;

    /* The controller goes on to the next frame, and its interrupt comes in, right after the driver read the number */
    if (Port == &Registers.FrameNumber && WrapAfterRead)
    {
        WrapAfterRead = FALSE;
        Registers.FrameNumber++;
        UhciUpdateCounter(&Extension);
    }
    return Value;
}

static VOID TestWritePort(PUSHORT Port, USHORT Value)
{
    if (Port == &Registers.HcStatus.AsUSHORT)
        *Port &= ~Value;
    else
        *Port = Value;
}

/* usbport computes an address from the buffer of the endpoint it is given, whatever the address is */
static PVOID NTAPI MapAddress(ULONG Address, PVOID MiniportExtension, PVOID MiniportEndpoint)
{
    TEST_ENDPOINT *Endpoint = CONTAINING_RECORD(MiniportEndpoint, TEST_ENDPOINT, Miniport);
    ULONG Offset = Address - (EP_PA + (ULONG)(Endpoint - Endpoints) * EP_STRIDE);

    if (Offset >= EP_BYTES)
        return EndpointBuffer[Endpoint - Endpoints];
    return EndpointBuffer[Endpoint - Endpoints] + Offset;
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

static ULONG NTAPI InvalidateEndpoint(PVOID MiniportExtension, PVOID MiniportEndpoint)
{
    return 0;
}

static ULONG NTAPI InvalidateRootHub(PVOID MiniportExtension)
{
    return 0;
}

static VOID Reset(ULONG FirstFrame, BOOLEAN Input)
{
    static DRIVER_OBJECT DriverObject;
    static UNICODE_STRING Path;
    USBPORT_ENDPOINT_PROPERTIES Properties;
    USBPORT_ENDPOINT_REQUIREMENTS Requirements;
    ULONG i;

    memset(&Extension, 0, sizeof(Extension));
    memset(&Resources, 0, sizeof(Resources));
    memset(&Registers, 0, sizeof(Registers));
    memset(Endpoints, 0, sizeof(Endpoints));
    memset(EndpointBuffer, 0, sizeof(EndpointBuffer));
    CompletedCount = 0;
    SendStatus = 0;
    DriverEntry(&DriverObject, &Path);
    RegPacket.UsbPortGetMappedVirtualAddress = MapAddress;
    RegPacket.UsbPortCompleteTransfer = CompleteTransfer;
    RegPacket.UsbPortCompleteIsoTransfer = CompleteIsoTransfer;
    RegPacket.UsbPortInvalidateEndpoint = InvalidateEndpoint;
    RegPacket.UsbPortInvalidateRootHub = InvalidateRootHub;

    Extension.BaseRegister = &Registers;
    Extension.HcResourcesVA = &Resources;
    Extension.HcResourcesPA = HC_PA;
    UhciInitializeSchedule(&Extension, &Resources, HC_PA);
    Resources.FrameList[0] = Extension.StaticTD->PhysicalAddress;
    memcpy(CleanFrameList, Resources.FrameList, sizeof(CleanFrameList));
    Frame = FirstFrame;
    Registers.FrameNumber = Frame & UHCI_FRNUM_FRAME_MASK;
    Extension.FrameHighPart = Frame & ~UHCI_FRNUM_INDEX_MASK;

    for (i = 0; i < ENDPOINTS; i++)
    {
        memset(&Properties, 0, sizeof(Properties));
        Properties.TransferType = USBPORT_TRANSFER_TYPE_ISOCHRONOUS;
        Properties.DeviceSpeed = UsbFullSpeed;
        Properties.DeviceAddress = 5 + i;
        Properties.EndpointAddress = 1;
        Properties.Direction = Input ? 0 : USBPORT_TRANSFER_DIRECTION_OUT;
        Properties.Period = ENDPOINT_INTERRUPT_1ms;
        Properties.TotalMaxPacketSize = Properties.MaxPacketSize = 1023;
        RegPacket.QueryEndpointRequirements(&Extension, &Properties, &Requirements);
        HOST_CHECK(PORT_BUFFER_LENGTH(Requirements.HeaderBufferSize) <= EP_BYTES);
        Properties.BufferVA = (ULONG_PTR)EndpointBuffer[i];
        Properties.BufferPA = EP_PA + i * EP_STRIDE;
        Properties.BufferLength = PORT_BUFFER_LENGTH(Requirements.HeaderBufferSize);
        HOST_CHECK(RegPacket.OpenEndpoint(&Extension, &Properties, &Endpoints[i].Miniport) == MP_STATUS_SUCCESS);
    }
}

/* Pages of a buffer that follow each other for the program are apart in memory */
static ULONG DataAddress(ULONG Buffer, ULONG Offset)
{
    return DATA_PA + Buffer * DATA_STRIDE + (Offset >> PAGE_SHIFT) * 3 * PAGE_SIZE + (Offset & (PAGE_SIZE - 1));
}

static PUCHAR BusAddress(ULONG Address)
{
    ULONG Buffer, Page;

    if (Address >= DATA_PA)
    {
        Buffer = (Address - DATA_PA) / DATA_STRIDE;
        Page = (Address - DATA_PA) % DATA_STRIDE / PAGE_SIZE;
        if (Buffer >= ENDPOINTS * TRANSFERS || Page % 3 || Page / 3 * PAGE_SIZE >= sizeof(Data[0]))
            return NULL;
        return &Data[Buffer][Page / 3 * PAGE_SIZE + (Address & (PAGE_SIZE - 1))];
    }
    if (Address >= EP_PA && (Address - EP_PA) / EP_STRIDE < ENDPOINTS && (Address - EP_PA) % EP_STRIDE < EP_BYTES)
        return &EndpointBuffer[(Address - EP_PA) / EP_STRIDE][(Address - EP_PA) % EP_STRIDE];
    if (Address >= HC_PA && Address - HC_PA < sizeof(Resources))
        return (PUCHAR)&Resources + (Address - HC_PA);
    return NULL;
}

static MPSTATUS SubmitAt(ULONG Ep, ULONG Index, ULONG Packets, ULONG Bytes, ULONG FirstOffset, ULONG Flags)
{
    TEST_TRANSFER *Transfer = &Endpoints[Ep].Transfers[Index];
    ULONG i, Done, Part, Buffer = Ep * TRANSFERS + Index;

    Transfer->Parameters.TransferBufferLength = Packets * Bytes;
    Transfer->Parameters.TransferFlags = Flags;
    Transfer->Block.NumberOfPackets = Packets;
    Transfer->Block.TransferFlags = Flags;
    Transfer->Block.SgList = &Transfer->Sg;
    Transfer->Completed = 0;
    for (i = 0; i < Packets; i++)
    {
        Transfer->Block.Packets[i].Offset = i * Bytes;
        Transfer->Block.Packets[i].Length = Bytes;
        Transfer->Block.Packets[i].ActualLength = 0;
        Transfer->Block.Packets[i].Status = USBD_STATUS_ISO_NOT_ACCESSED_BY_HW;
    }
    for (i = 0, Done = 0; Done < Packets * Bytes; i++, Done += Part)
    {
        Part = min(PAGE_SIZE - ((FirstOffset + Done) & (PAGE_SIZE - 1)), Packets * Bytes - Done);
        Transfer->Sg.SgElement[i].SgPhysicalAddress.QuadPart = DataAddress(Buffer, FirstOffset + Done);
        Transfer->Sg.SgElement[i].SgTransferLength = Part;
        Transfer->Sg.SgElement[i].SgOffset = Done;
    }
    Transfer->Sg.SgElementCount = i;
    Transfer->Sg.MappedSystemVa = Data[Buffer] + FirstOffset;
    if (!(Flags & USBD_TRANSFER_DIRECTION_IN))
    {
        for (i = 0; i < Packets; i++)
            memset(Data[Buffer] + FirstOffset + i * Bytes, Buffer * 16 + i + 1, Bytes);
    }
    return RegPacket.SubmitIsoTransfer(&Extension, &Endpoints[Ep].Miniport, &Transfer->Parameters, &Transfer->Miniport, &Transfer->Block);
}

static MPSTATUS Submit(ULONG Ep, ULONG Index, ULONG Packets, ULONG Bytes, ULONG FirstOffset)
{
    return SubmitAt(Ep, Index, Packets, Bytes, FirstOffset, USBD_START_ISO_TRANSFER_ASAP);
}

/* The descriptors of a frame from a link on, as the UHCI design guide has it in 3.1 and 3.2. Answers whether they lead to the queues. */
static BOOLEAN RunLinks(ULONG Link)
{
    PUHCI_TD TD;
    TEST_ENDPOINT *Endpoint;
    PUCHAR Bytes;
    ULONG Steps, Length;

    for (Steps = 0; Steps < 100; Steps++)
    {
        if (Link & UHCI_TD_LINK_PTR_TERMINATE)
            return FALSE;
        if (Link & UHCI_TD_LINK_PTR_QH)
            return (Link & UHCI_TD_LINK_POINTER_MASK) == (CleanFrameList[(Frame & 31) + 32] & UHCI_TD_LINK_POINTER_MASK) ||
                   (Link & UHCI_TD_LINK_POINTER_MASK) == (CleanFrameList[32] & UHCI_TD_LINK_POINTER_MASK);
        TD = (PUHCI_TD)BusAddress(Link & UHCI_TD_LINK_POINTER_MASK);
        if (!TD)
            return FALSE;
        if (TD->ControlStatus.Status & UHCI_TD_STS_ACTIVE)
        {
            Endpoint = &Endpoints[TD->Token.DeviceAddress - 5];
            Length = (TD->Token.MaximumLength + 1) & 0x7FF;
            if (TD->Token.PIDCode == UHCI_TD_PID_IN)
                Length = min(Length, ReceiveLength);
            HOST_CHECK(TD->ControlStatus.IsochronousType);
            Endpoint->SentCount[Frame]++;
            Endpoint->SentLength[Frame] = Length;
            if (Length)
            {
                Bytes = BusAddress(TD->Buffer);
                HOST_CHECK_MSG(Bytes && BusAddress(TD->Buffer + Length - 1) == Bytes + Length - 1, "a packet is outside its buffer");
                if (TD->Token.PIDCode == UHCI_TD_PID_IN)
                {
                    memset(Bytes, Frame | 0x80, Length);
                }
                else
                {
                    Endpoint->SentFirst[Frame] = Bytes[0];
                    Endpoint->SentLast[Frame] = Bytes[Length - 1];
                }
            }
            TD->ControlStatus.ActualLength = SendStatus ? UHCI_TD_LENGTH_NULL : Length - 1;
            TD->ControlStatus.Status = SendStatus;
        }
        if (TD->ControlStatus.InterruptOnComplete)
            Registers.HcStatus.Interrupt = 1;
        Link = TD->NextElement;
    }
    return FALSE;
}

static VOID NextFrame(VOID)
{
    Registers.FrameNumber = ++Frame & UHCI_FRNUM_FRAME_MASK;
}

static VOID Interrupt(VOID)
{
    if (Registers.HcStatus.Interrupt && RegPacket.InterruptService(&Extension))
        RegPacket.InterruptDpc(&Extension, TRUE);
}

static VOID PollAll(VOID)
{
    ULONG i;

    for (i = 0; i < ENDPOINTS; i++)
        RegPacket.PollEndpoint(&Extension, &Endpoints[i].Miniport);
}

static VOID RunFrame(VOID)
{
    NextFrame();
    HOST_CHECK_MSG(RunLinks(Resources.FrameList[Frame & UHCI_FRAME_LIST_INDEX_MASK]), "frame %u does not lead to its interrupt queue", Frame);
    Interrupt();
    PollAll();
}

static VOID RunFrames(ULONG Count)
{
    while (Count--)
        RunFrame();
}

static VOID CheckSent(const char *Name, ULONG Ep, ULONG Index, ULONG Packets, ULONG Bytes)
{
    TEST_ENDPOINT *Endpoint = &Endpoints[Ep];
    TEST_TRANSFER *Transfer = &Endpoint->Transfers[Index];
    ULONG i, At = Transfer->Block.StartFrame;
    UCHAR Value;

    HOST_CHECK_MSG(Transfer->Completed && Transfer->Length == Packets * Bytes, "%s: transfer %u of endpoint %u sent %u bytes", Name, Index, Ep, Transfer->Length);
    for (i = 0; i < Packets; i++, At++)
    {
        Value = (UCHAR)((Ep * TRANSFERS + Index) * 16 + i + 1);
        HOST_CHECK_MSG(Endpoint->SentCount[At] == 1, "%s: packet %u of transfer %u goes out in %u parts", Name, i, Index, Endpoint->SentCount[At]);
        HOST_CHECK_MSG(Endpoint->SentLength[At] == Bytes &&
                       (Bytes == 0 || (Endpoint->SentFirst[At] == Value && Endpoint->SentLast[At] == Value)),
                       "%s: packet %u of transfer %u is not what goes out", Name, i, Index);
        HOST_CHECK_MSG(Transfer->Block.Packets[i].Status == USBD_STATUS_SUCCESS && Transfer->Block.Packets[i].ActualLength == Bytes,
                       "%s: packet %u of transfer %u has status %x", Name, i, Index, Transfer->Block.Packets[i].Status);
    }
}

static VOID CheckIdle(const char *Name)
{
    HOST_CHECK_MSG(!memcmp(CleanFrameList, Resources.FrameList, sizeof(CleanFrameList)), "%s: the frame list is not as it was before", Name);
}

static VOID TestStream(const char *Name, ULONG FirstFrame, ULONG Count, ULONG Packets, ULONG Bytes, ULONG FirstOffset)
{
    ULONG i, Ep, First;

    Reset(FirstFrame, FALSE);
    for (i = 0; i < TRANSFERS; i++)
    {
        for (Ep = 0; Ep < Count; Ep++)
            HOST_CHECK_MSG(Submit(Ep, i, Packets, Bytes, FirstOffset) == MP_STATUS_SUCCESS, "%s: transfer %u is refused", Name, i);
    }
    First = Endpoints[0].Transfers[0].Block.StartFrame;
    HOST_CHECK_MSG(First > FirstFrame, "%s: the first transfer starts in the past", Name);
    RunFrames(First + TRANSFERS * Packets - FirstFrame);
    for (i = 0; i < TRANSFERS; i++)
    {
        for (Ep = 0; Ep < Count; Ep++)
        {
            HOST_CHECK_MSG(Endpoints[Ep].Transfers[i].Block.StartFrame == First + i * Packets, "%s: transfer %u does not follow the one before it", Name, i);
            CheckSent(Name, Ep, i, Packets, Bytes);
        }
    }
    CheckIdle(Name);
}

static VOID TestInput(VOID)
{
    TEST_TRANSFER *Transfer = &Endpoints[0].Transfers[0];
    ULONG i, j;

    Reset(100, TRUE);
    ReceiveLength = 990;
    HOST_CHECK(SubmitAt(0, 0, 10, 1000, 3900, USBD_START_ISO_TRANSFER_ASAP | USBD_TRANSFER_DIRECTION_IN) == MP_STATUS_SUCCESS);
    RunFrames(15);
    HOST_CHECK_MSG(Transfer->Completed && Transfer->Length == 9900, "short packets: %u bytes came in", Transfer->Length);
    for (i = 0; i < 10; i++)
    {
        HOST_CHECK(Transfer->Block.Packets[i].Status == USBD_STATUS_SUCCESS && Transfer->Block.Packets[i].ActualLength == 990);
        for (j = 0; j < 990 && Data[0][3900 + i * 1000 + j] == (UCHAR)((Transfer->Block.StartFrame + i) | 0x80); j++);
        HOST_CHECK_MSG(j == 990, "packet %u: byte %u is not the one that came in", i, j);
    }

    Reset(100, TRUE);
    ReceiveLength = 0;
    SendStatus = UHCI_TD_STS_TIMEOUT_CRC_ERROR;
    HOST_CHECK(SubmitAt(0, 0, 5, 100, 0, USBD_START_ISO_TRANSFER_ASAP | USBD_TRANSFER_DIRECTION_IN) == MP_STATUS_SUCCESS);
    RunFrames(10);
    HOST_CHECK_MSG(Transfer->Completed && Transfer->Length == 0, "damaged packets still complete the transfer");
    HOST_CHECK(USBD_ERROR(Transfer->Block.Packets[2].Status) && Transfer->Block.Packets[2].Status != USBD_STATUS_ISO_NOT_ACCESSED_BY_HW);
}

/* usbport asks for an interrupt in the next frame, and for a look at the controller, whenever it likes */
static VOID TestLongStream(VOID)
{
    ULONG i, Next = 0, Sent = 0, First;

    Reset(700, FALSE);
    for (i = 0; i < TRANSFERS; i++)
        HOST_CHECK(Submit(0, i, 5, 192, 0) == MP_STATUS_SUCCESS);
    First = Endpoints[0].Transfers[0].Block.StartFrame;
    while (Frame < 5000)
    {
        RunFrame();
        if (Frame % 7 == 0)
            RegPacket.InterruptNextSOF(&Extension);
        if (Frame % 500 == 0)
            RegPacket.PollController(&Extension);
        if (Endpoints[0].Transfers[Next].Completed)
        {
            for (i = 0; i < 5; i++)
                Sent += Endpoints[0].Transfers[Next].Block.Packets[i].Status == USBD_STATUS_SUCCESS;
            HOST_CHECK_MSG(Submit(0, Next, 5, 192, 0) == MP_STATUS_SUCCESS, "long stream: a transfer is refused in frame %u", Frame);
            Next = (Next + 1) % TRANSFERS;
        }
    }
    HOST_CHECK_MSG(Sent >= 5000 - First - 5, "long stream: %u packets went out in %u frames", Sent, 5000 - First);
    for (i = First; i < 5000 && Endpoints[0].SentCount[i] == 1; i++);
    HOST_CHECK_MSG(i == 5000, "long stream: %u packets in frame %u", Endpoints[0].SentCount[i], i);
}

static VOID TestUnderrun(VOID)
{
    Reset(100, FALSE);
    HOST_CHECK(Submit(0, 0, 5, 192, 0) == MP_STATUS_SUCCESS);
    RunFrames(40);
    HOST_CHECK(Submit(0, 1, 5, 192, 0) == MP_STATUS_SUCCESS);
    HOST_CHECK_MSG(Endpoints[0].Transfers[1].Block.StartFrame > Frame, "after a pause: the transfer starts in the past");
    RunFrames(10);
    CheckSent("after a pause", 0, 1, 5, 192);
}

/* The controller never came to these frames. The packets are lost, they do not go out when the frame list comes around. */
static VOID TestMissed(VOID)
{
    TEST_TRANSFER *Transfer = &Endpoints[0].Transfers[0];
    ULONG i;

    Reset(100, FALSE);
    HOST_CHECK(Submit(0, 0, 5, 192, 0) == MP_STATUS_SUCCESS);
    for (i = 0; i < 20; i++)
        NextFrame();
    PollAll();
    HOST_CHECK_MSG(Transfer->Completed && Transfer->Length == 0, "missed frames: the transfer does not complete");
    HOST_CHECK(Transfer->Block.Packets[4].Status == USBD_STATUS_ISO_NOT_ACCESSED_BY_HW);
    CheckIdle("missed frames");
}

/* A controller that was reset counts its frames from zero and has new lists */
static VOID TestReset(VOID)
{
    Reset(3000, FALSE);
    HOST_CHECK(Submit(0, 0, 5, 192, 0) == MP_STATUS_SUCCESS);
    UhciInitializeSchedule(&Extension, &Resources, HC_PA);
    Resources.FrameList[0] = Extension.StaticTD->PhysicalAddress;
    Extension.FrameHighPart = 0;
    Frame = 0;
    RunFrames(2);
    HOST_CHECK_MSG(Endpoints[0].Transfers[0].Completed == 1, "a transfer from before the reset does not complete");
    HOST_CHECK(Submit(0, 1, 5, 192, 0) == MP_STATUS_SUCCESS);
    RunFrames(10);
    CheckSent("after a reset", 0, 1, 5, 192);
    CheckIdle("after a reset");
}

static VOID TestFull(VOID)
{
    ULONG i;
    MPSTATUS Status = MP_STATUS_SUCCESS;

    Reset(100, FALSE);
    for (i = 0; i < 100 && Status == MP_STATUS_SUCCESS; i++)
        Status = Submit(0, 0, PACKETS, 100, 0);
    HOST_CHECK_MSG(Status == MP_STATUS_NO_RESOURCES, "a full endpoint answers %x", Status);
}

static VOID TestStartFrame(VOID)
{
    TEST_TRANSFER *Transfers = Endpoints[0].Transfers;

    Reset(100, FALSE);
    Transfers[0].Block.StartFrame = Frame + 20;
    HOST_CHECK(SubmitAt(0, 0, 5, 192, 0, 0) == MP_STATUS_SUCCESS);
    HOST_CHECK(Transfers[0].Block.StartFrame == Frame + 20);
    Transfers[1].Block.StartFrame = Frame + 22;
    HOST_CHECK_MSG(SubmitAt(0, 1, 5, 192, 0, 0) == MP_STATUS_FAILURE, "a transfer in the frames of another one is taken");
    Transfers[1].Block.StartFrame = Frame - 1;
    HOST_CHECK_MSG(SubmitAt(0, 1, 5, 192, 0, 0) == MP_STATUS_FAILURE, "a transfer in the past is taken");
    Transfers[1].Block.StartFrame = Frame + 5000;
    HOST_CHECK_MSG(SubmitAt(0, 1, 5, 192, 0, 0) == MP_STATUS_FAILURE, "a transfer too far ahead is taken");
    RunFrames(30);
    CheckSent("start frame", 0, 0, 5, 192);
    CheckIdle("start frame");
}

static VOID TestAbort(ULONG Which)
{
    ULONG i, Length = 0, First, Link;

    Reset(100, FALSE);
    for (i = 0; i < 3; i++)
    {
        HOST_CHECK(Submit(1, i, 5, 192, 0) == MP_STATUS_SUCCESS);
        HOST_CHECK(Submit(0, i, 5, 192, 0) == MP_STATUS_SUCCESS);
    }
    First = Endpoints[0].Transfers[0].Block.StartFrame + 5 * Which;

    /* The controller has read the link to the first packet, but not yet the packet */
    Link = Resources.FrameList[First];
    RegPacket.SetEndpointState(&Extension, &Endpoints[0].Miniport, USBPORT_ENDPOINT_PAUSED);
    HOST_CHECK_MSG(RegPacket.GetEndpointState(&Extension, &Endpoints[0].Miniport) == USBPORT_ENDPOINT_PAUSED, "a paused endpoint says it is not");
    RegPacket.AbortTransfer(&Extension, &Endpoints[0].Miniport, &Endpoints[0].Transfers[Which].Miniport, &Length);
    HOST_CHECK(Length == 0);
    memset(&Endpoints[0].Transfers[Which].Miniport, 0xCC, sizeof(UHCI_TRANSFER));
    i = Frame;
    Frame = First;
    HOST_CHECK_MSG(RunLinks(Link), "abort of transfer %u: the controller loses its way", Which);
    HOST_CHECK_MSG(Endpoints[0].SentCount[First] == 0, "abort of transfer %u: the controller still sends it", Which);
    if (Endpoints[1].SentCount[First])
        Endpoints[1].SentCount[First]--;
    Frame = i;

    RegPacket.SetEndpointState(&Extension, &Endpoints[0].Miniport, USBPORT_ENDPOINT_ACTIVE);
    RunFrames(25);
    for (i = 0; i < 3; i++)
    {
        if (i != Which)
            CheckSent("abort", 0, i, 5, 192);
        else
            HOST_CHECK_MSG(!Endpoints[0].Transfers[i].Completed && Endpoints[0].SentCount[First] == 0, "abort of transfer %u: it goes on", Which);
    }
    CheckIdle("abort");
}

/* Nothing of a paused endpoint goes out, so that usbport may end its transfers one frame later */
static VOID TestPause(VOID)
{
    ULONG i;

    Reset(100, FALSE);
    HOST_CHECK(Submit(0, 0, 20, 192, 0) == MP_STATUS_SUCCESS);
    RunFrames(5);
    RegPacket.SetEndpointState(&Extension, &Endpoints[0].Miniport, USBPORT_ENDPOINT_PAUSED);
    RunFrames(5);
    for (i = 106; i <= 110; i++)
        HOST_CHECK_MSG(Endpoints[0].SentCount[i] == 0, "a paused endpoint sends in frame %u", i);
    RegPacket.SetEndpointState(&Extension, &Endpoints[0].Miniport, USBPORT_ENDPOINT_ACTIVE);
    RunFrames(20);
    HOST_CHECK(Endpoints[0].Transfers[0].Completed);
    HOST_CHECK(Endpoints[0].SentCount[115] == 1);
    CheckIdle("pause");
}

static VOID TestFrameNumber(VOID)
{
    ULONG Number;

    Reset(1023, FALSE);
    WrapAfterRead = TRUE;
    Number = RegPacket.Get32BitFrameNumber(&Extension);
    HOST_CHECK_MSG(Number == 1023 || Number == 1024, "the frame after 1022 is %u", Number);
}

static VOID TestSound(VOID)
{
    TestStream("sound", 100, 1, 5, 192, 0);
}

static VOID TestListEnd(VOID)
{
    TestStream("around the end of the frame list", 1010, 1, 5, 192, 0);
}

static VOID TestTwoEndpoints(VOID)
{
    TestStream("two endpoints", 1010, 2, 5, 192, 0);
}

static VOID TestPageCrossing(VOID)
{
    ULONG i;

    TestStream("packets across pages", 100, 2, 10, 1000, 3900);
    for (i = 0; i < 20; i++)
    {
        HOST_CHECK_MSG(Submit(0, 0, 10, 1000, 3900) == MP_STATUS_SUCCESS, "packets across pages: transfer %u of a long stream is refused", i);
        RunFrames(12);
        CheckSent("packets across pages", 0, 0, 10, 1000);
    }
}

static VOID TestEmptyPackets(VOID)
{
    TestStream("empty packets", 100, 1, 5, 0, 0);
}

static VOID TestAborts(VOID)
{
    TestAbort(0);
    TestAbort(1);
    TestAbort(2);
}

/* Each in a process of its own: a driver that loses its lists goes around in them forever */
int main(void)
{
    static const struct
    {
        const char *Name;
        VOID (*Test)(VOID);
    } Tests[] =
    {
        { "sound", TestSound },
        { "end of the frame list", TestListEnd },
        { "two endpoints", TestTwoEndpoints },
        { "packets across pages", TestPageCrossing },
        { "empty packets", TestEmptyPackets },
        { "input", TestInput },
        { "long stream", TestLongStream },
        { "after a pause", TestUnderrun },
        { "missed frames", TestMissed },
        { "controller reset", TestReset },
        { "full endpoint", TestFull },
        { "start frame", TestStartFrame },
        { "abort", TestAborts },
        { "pause", TestPause },
        { "frame number", TestFrameNumber },
    };
    pid_t Children[RTL_NUMBER_OF(Tests)];
    ULONG i;
    int Status;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        Children[i] = fork();
        if (!Children[i])
        {
            alarm(10);
            Tests[i].Test();
            _exit(HOST_CHECK_DONE());
        }
    }
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        waitpid(Children[i], &Status, 0);
        HOST_CHECK_MSG(WIFEXITED(Status), "%s: the driver crashed or hung, signal %d", Tests[i].Name, WTERMSIG(Status));
        HOST_CHECK_MSG(!WIFEXITED(Status) || WEXITSTATUS(Status) == 0, "%s: failed", Tests[i].Name);
    }
    return HOST_CHECK_DONE();
}
