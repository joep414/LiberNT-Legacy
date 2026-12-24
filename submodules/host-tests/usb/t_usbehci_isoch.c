/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An EHCI controller sends and receives the packets of isochronous transfers, split for a hub or at high speed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbehci/usbehci.c"
#include "drivers/usb/usbehci/iso.c"
#include <hostrt.h>

#define RESOURCES_PA    0x01000000
#define EP_PA(n)        (0x02000000 + (n) * 0x01000000)
#define DATA_PA         0x40000000
#define ISO_TD_BYTES    0x80
#define PACKETS         128
#define TRANSFERS       4
#define ENDPOINTS       2
#define LOG             4096
#define FIRST_FRAME     1000

/* USBPORT_AllocateCommonBuffer gives the endpoint all of the pages but its header, 40 bytes on i386 */
#define PORT_BUFFER_LENGTH(Bytes) (ROUND_TO_PAGES((Bytes) + 40) - 40)

typedef struct _TEST_TRANSFER
{
    USBPORT_TRANSFER_PARAMETERS Parameters;
    EHCI_TRANSFER Miniport;
    union
    {
        USBPORT_ISO_BLOCK Block;
        UCHAR BlockBytes[USBPORT_ISO_BLOCK_SIZE(PACKETS)];
    };
    union
    {
        USBPORT_SCATTER_GATHER_LIST Sg;
        UCHAR SgBytes[sizeof(USBPORT_SCATTER_GATHER_LIST) + 200 * sizeof(USBPORT_SCATTER_GATHER_ELEMENT)];
    };
    ULONG Completed;
    ULONG Length;
} TEST_TRANSFER;

typedef struct _TEST_ENDPOINT
{
    EHCI_ENDPOINT Miniport;
    TEST_TRANSFER Transfers[TRANSFERS];
    ULONG Completions;
    ULONG Start, Complete;
} TEST_ENDPOINT;

typedef struct _PACKET
{
    ULONG Microframe, Address, Length, Device;
} PACKET;

static DECLSPEC_ALIGN(4096) UCHAR EndpointBuffers[ENDPOINTS][EHCI_MAX_HS_ISO_HEADER_BUFFER_SIZE + PAGE_SIZE];
static DECLSPEC_ALIGN(4096) EHCI_HC_RESOURCES Resources;
static EHCI_HW_REGISTERS Registers;
static EHCI_EXTENSION Extension;
static TEST_ENDPOINT Endpoints[ENDPOINTS];
static ULONG Interrupts;

/* What went over the bus */
static ULONG Microframe;
static PACKET Bus[LOG];
static ULONG BusCount;
static ULONG ReceiveLength, ReceiveStatus;
static VOID (*Software)(VOID);

NTSTATUS NTAPI USBPORT_RegisterUSBPortDriver(PDRIVER_OBJECT DriverObject, ULONG Version, PUSBPORT_REGISTRATION_PACKET Packet)
{
    return STATUS_SUCCESS;
}

ULONG NTAPI USBPORT_GetHciMn(VOID)
{
    return USBPORT_HCI_MN;
}

static VOID NTAPI CompleteTransfer(PVOID MiniportExtension, PVOID MiniportEndpoint, PVOID Parameters, USBD_STATUS Status, ULONG Length)
{
    HOST_CHECK_MSG(0, "an isochronous transfer completed as another kind");
}

static ULONG NTAPI CompleteIsoTransfer(PVOID MiniportExtension, PVOID MiniportEndpoint, PVOID Parameters, ULONG Length)
{
    TEST_TRANSFER *Transfer = CONTAINING_RECORD(Parameters, TEST_TRANSFER, Parameters);
    TEST_ENDPOINT *Endpoint = CONTAINING_RECORD(MiniportEndpoint, TEST_ENDPOINT, Miniport);

    HOST_CHECK_MSG(!Transfer->Completed, "a transfer completes twice");
    Transfer->Completed = ++Endpoint->Completions;
    Transfer->Length = Length;
    return Length;
}

static ULONG Frame(VOID)
{
    return Microframe / 8;
}

static VOID SetFrame(ULONG Value)
{
    Microframe = Value * 8;
    Registers.FrameIndex = Microframe & 0x3FFF;
}

static VOID Reset(VOID)
{
    static DRIVER_OBJECT DriverObject;
    static UNICODE_STRING Path;

    memset(&Extension, 0, sizeof(Extension));
    memset(&Resources, 0, sizeof(Resources));
    memset(&Registers, 0, sizeof(Registers));
    memset(Endpoints, 0, sizeof(Endpoints));
    memset(EndpointBuffers, 0xCC, sizeof(EndpointBuffers));
    BusCount = Interrupts = ReceiveLength = ReceiveStatus = 0;
    Software = NULL;
    DriverEntry(&DriverObject, &Path);
    RegPacket.UsbPortCompleteTransfer = CompleteTransfer;
    RegPacket.UsbPortCompleteIsoTransfer = CompleteIsoTransfer;
    Extension.OperationalRegs = &Registers;
    HOST_CHECK(EHCI_InitializeSchedule(&Extension, (ULONG_PTR)&Resources, RESOURCES_PA) == MP_STATUS_SUCCESS);
    SetFrame(FIRST_FRAME);
}

static MPSTATUS Open(ULONG Index, BOOLEAN Input, USB_DEVICE_SPEED Speed, ULONG Bytes, ULONG Period, UCHAR Start, UCHAR Complete, ULONG BufferLength)
{
    USBPORT_ENDPOINT_PROPERTIES Properties;
    USBPORT_ENDPOINT_REQUIREMENTS Requirements;
    MPSTATUS Status;

    memset(&Properties, 0, sizeof(Properties));
    Properties.TransferType = USBPORT_TRANSFER_TYPE_ISOCHRONOUS;
    Properties.DeviceSpeed = Speed;
    Properties.DeviceAddress = 5 + Index;
    Properties.EndpointAddress = Input ? 0x82 : 0x01;
    Properties.Direction = Input ? 0 : USBPORT_TRANSFER_DIRECTION_OUT;
    Properties.Period = Period;
    Properties.MaxPacketSize = min(Bytes, 1024);
    Properties.TransactionPerMicroframe = (Bytes + 1023) / 1024;
    Properties.TotalMaxPacketSize = Bytes;
    Properties.HubAddr = 3;
    Properties.PortNumber = 9;
    Properties.TtPortNumber = 2;
    Properties.InterruptScheduleMask = Start;
    Properties.SplitCompletionMask = Complete;
    RegPacket.QueryEndpointRequirements(&Extension, &Properties, &Requirements);
    HOST_CHECK(PORT_BUFFER_LENGTH(Requirements.HeaderBufferSize) <= sizeof(EndpointBuffers[Index]));
    Properties.BufferVA = (ULONG_PTR)EndpointBuffers[Index];
    Properties.BufferPA = EP_PA(Index);
    Properties.BufferLength = BufferLength ? BufferLength : PORT_BUFFER_LENGTH(Requirements.HeaderBufferSize);
    Endpoints[Index].Start = Start;
    Endpoints[Index].Complete = Complete;
    Status = RegPacket.OpenEndpoint(&Extension, &Properties, &Endpoints[Index].Miniport);
    if (Status == MP_STATUS_SUCCESS)
    {
        HOST_CHECK(RegPacket.GetEndpointState(&Extension, &Endpoints[Index].Miniport) == USBPORT_ENDPOINT_PAUSED);
        RegPacket.SetEndpointState(&Extension, &Endpoints[Index].Miniport, USBPORT_ENDPOINT_ACTIVE);
        HOST_CHECK(RegPacket.GetEndpointState(&Extension, &Endpoints[Index].Miniport) == USBPORT_ENDPOINT_ACTIVE);
    }
    return Status;
}

/* Pages of a buffer that follow each other for the program are apart in memory */
static ULONG DataAddress(ULONG Index, ULONG Which, ULONG Offset)
{
    return DATA_PA + (Index * TRANSFERS + Which) * 0x01000000 + (Offset >> PAGE_SHIFT) * 3 * PAGE_SIZE + (Offset & (PAGE_SIZE - 1));
}

static MPSTATUS SubmitAt(ULONG Index, ULONG Which, ULONG Packets, ULONG Bytes, ULONG FirstOffset, BOOLEAN Input, ULONG Flags, ULONG StartFrame)
{
    TEST_TRANSFER *Transfer = &Endpoints[Index].Transfers[Which];
    ULONG i, Done, Part;

    memset(Transfer, 0, sizeof(*Transfer));
    Transfer->Parameters.TransferBufferLength = Packets * Bytes;
    Transfer->Parameters.TransferFlags = Flags | (Input ? USBD_TRANSFER_DIRECTION_IN : 0);
    Transfer->Block.StartFrame = StartFrame;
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
        Transfer->Sg.SgElement[i].SgPhysicalAddress.QuadPart = DataAddress(Index, Which, FirstOffset + Done);
        Transfer->Sg.SgElement[i].SgTransferLength = Part;
        Transfer->Sg.SgElement[i].SgOffset = Done;
    }
    Transfer->Sg.SgElementCount = i;
    return RegPacket.SubmitIsoTransfer(&Extension, &Endpoints[Index].Miniport, &Transfer->Parameters, &Transfer->Miniport, &Transfer->Block);
}

static MPSTATUS Submit(ULONG Index, ULONG Which, ULONG Packets, ULONG Bytes, ULONG FirstOffset, BOOLEAN Input)
{
    return SubmitAt(Index, Which, Packets, Bytes, FirstOffset, Input, USBD_START_ISO_TRANSFER_ASAP, 0);
}

static PVOID Descriptor(ULONG Address)
{
    ULONG i;

    for (i = 0; i < ENDPOINTS; i++)
    {
        if (Address >= EP_PA(i) && Address < EP_PA(i) + sizeof(EndpointBuffers[i]))
            return EndpointBuffers[i] + (Address - EP_PA(i));
    }
    HOST_CHECK_MSG(0, "the controller follows a link to %x", Address);
    return NULL;
}

static VOID Record(ULONG Address, ULONG Length, ULONG Device)
{
    if (BusCount == LOG)
        return;
    Bus[BusCount].Microframe = Microframe;
    Bus[BusCount].Address = Address;
    Bus[BusCount].Length = Length;
    Bus[BusCount++].Device = Device;
}

/* EHCI 1.0, 4.12.3.3 */
static VOID RunSplit(PEHCI_SPLIT_ISOCHRONOUS_TD TD, ULONG Bit)
{
    EHCI_SPLIT_TRANSFER_STATE State = TD->TransferState;
    TEST_ENDPOINT *Endpoint;
    ULONG Device = TD->EndpointCharacteristics.DeviceAddress, Address, Length, Position;

    if (!(State.Status & EHCI_TOKEN_STATUS_ACTIVE))
        return;
    HOST_CHECK(Device == 5 || Device == 6);
    Endpoint = &Endpoints[Device == 6];
    HOST_CHECK(TD->EndpointCharacteristics.HubAddress == 3 && TD->EndpointCharacteristics.PortNumber == 2);
    HOST_CHECK(TD->BackPointer & TERMINATE_POINTER);
    HOST_CHECK(TD->MicroFrameControl.StartMask == Endpoint->Start && TD->MicroFrameControl.CompletionMask == Endpoint->Complete);
    Address = TD->Buffer[State.PageSelect].DataBuffer0 << 12 | TD->Buffer[0].CurrentOffset;

    if (!TD->EndpointCharacteristics.Direction)
    {
        if (!(TD->MicroFrameControl.StartMask & Bit))
            return;
        HOST_CHECK(TD->EndpointCharacteristics.EndpointNumber == 1);
        Length = min(State.TotalBytes, 188);
        Position = TD->Buffer[1].TransactionPosition;
        HOST_CHECK_MSG(TD->Buffer[1].TransactionCount == max(1, (State.TotalBytes + 187) / 188), "%u bytes are left for %u start splits",
                       State.TotalBytes, TD->Buffer[1].TransactionCount);
        HOST_CHECK_MSG(Position == (State.TotalBytes > 188 ? (Bit == 1 ? 1 : 2) : (Bit == 1 ? 0 : 3)), "a start split has position %u", Position);
        Record(Address, Length, Device);
        if (TD->Buffer[0].CurrentOffset + Length >= PAGE_SIZE)
            State.PageSelect = 1;
        TD->Buffer[0].CurrentOffset += Length;
        State.TotalBytes -= Length;
        if (--TD->Buffer[1].TransactionCount == 0)
            State.Status = 0;
        else
            TD->Buffer[1].TransactionPosition = TD->Buffer[1].TransactionCount == 1 ? 3 : 2;
    }
    else if (TD->MicroFrameControl.StartMask & Bit)
    {
        HOST_CHECK(TD->EndpointCharacteristics.EndpointNumber == 2);
        State.Status |= EHCI_TOKEN_STATUS_SPLIT_STATE;
    }
    else if ((TD->MicroFrameControl.CompletionMask & Bit) && (State.Status & EHCI_TOKEN_STATUS_SPLIT_STATE) &&
             !(TD->MicroFrameControl.CompletionMask & ~(Bit * 2 - 1)))
    {
        Record(Address, State.TotalBytes, Device);
        State.TotalBytes -= min(ReceiveLength, State.TotalBytes);
        State.Status = ReceiveStatus;
    }
    TD->TransferState = State;
    if (State.InterruptOnComplete && !(State.Status & EHCI_TOKEN_STATUS_ACTIVE))
        Interrupts++;
}

/* EHCI 1.0, 4.7 */
static VOID RunHighSpeed(PEHCI_ISOCHRONOUS_TD TD, ULONG Index)
{
    EHCI_TRANSACTION_CONTROL Transaction = TD->Transaction[Index];
    ULONG Device = TD->Buffer[0].DeviceAddress, Offset, Page, Done, Part;

    if (!(Transaction.Status & 8))
        return;
    HOST_CHECK(Device == 5 || Device == 6);
    HOST_CHECK(TD->Buffer[2].Multi >= 1 && Transaction.xLength <= TD->Buffer[2].Multi * TD->Buffer[1].MaximumPacketSize);
    HOST_CHECK(TD->Buffer[0].EndpointNumber == (TD->Buffer[1].Direction ? 2 : 1));
    for (Done = 0, Offset = Transaction.xOffset, Page = Transaction.PageSelect; Done == 0 || Done < Transaction.xLength; Done += Part, Page++, Offset = 0)
    {
        Part = min(PAGE_SIZE - Offset, Transaction.xLength - Done);
        HOST_CHECK(Page < 7);
        Record(TD->Buffer[Page].DataBuffer << 12 | Offset, Part, Device);
        if (!Transaction.xLength)
            break;
    }
    if (TD->Buffer[1].Direction)
        Transaction.xLength = min(ReceiveLength, Transaction.xLength);
    Transaction.Status = ReceiveStatus;
    TD->Transaction[Index] = Transaction;
    if (Transaction.InterruptOnComplete)
        Interrupts++;
}

static VOID RunMicroframe(VOID)
{
    EHCI_LINK_POINTER Link;
    ULONG Slot = Frame() & 1023, Bit = 1 << (Microframe & 7), Count;
    PVOID TD;

    Link.AsULONG = Resources.PeriodicFrameList[Slot];
    for (Count = 0; !Link.Terminate && Link.Type != EHCI_LINK_TYPE_QH; Count++)
    {
        HOST_CHECK_MSG(Count < 16, "the list of frame %u has a loop", Frame());
        TD = Descriptor(Link.AsULONG & LINK_POINTER_MASK);
        if (Count == 16 || !TD)
            return;
        if (Link.Type == EHCI_LINK_TYPE_siTD)
            RunSplit(TD, Bit);
        else
            RunHighSpeed(TD, Microframe & 7);
        if (Software)
            Software();
        Link.AsULONG = *(ULONG *)TD;
    }
    HOST_CHECK_MSG((Link.AsULONG & LINK_POINTER_MASK) == EHCI_GetDummyQhForFrame(&Extension, Slot)->sqh.PhysicalAddress,
                   "the interrupt queue heads of frame %u are out of the schedule", Frame());
    Registers.FrameIndex = ++Microframe & 0x3FFF;
    if (!(Microframe & 0x1FFF))
    {
        Registers.HcInterruptEnable.AsULONG = Registers.HcStatus.AsULONG = 0;
        Registers.HcInterruptEnable.FrameListRollover = Registers.HcStatus.FrameListRollover = 1;
        HOST_CHECK(RegPacket.InterruptService(&Extension));
    }
}

static VOID PollAll(VOID)
{
    ULONG i;

    for (i = 0; i < ENDPOINTS; i++)
    {
        if (Endpoints[i].Start)
            RegPacket.PollEndpoint(&Extension, &Endpoints[i].Miniport);
    }
}

static VOID RunFrames(ULONG Count)
{
    for (Count *= 8; Count--; PollAll())
        RunMicroframe();
}

static VOID CheckScheduleEmpty(const char *Name)
{
    ULONG i;

    for (i = 0; i < 1024; i++)
    {
        if ((Resources.PeriodicFrameList[i] & LINK_POINTER_MASK) != EHCI_GetDummyQhForFrame(&Extension, i)->sqh.PhysicalAddress)
        {
            HOST_CHECK_MSG(0, "%s: a descriptor stays in frame %u", Name, i);
            return;
        }
    }
}

/* Every byte of the transfer goes out once, in its order, and in the frame of its packet */
static VOID CheckSent(const char *Name, ULONG Index, ULONG Which, ULONG Period, ULONG FirstMicroframe, ULONG FirstOffset)
{
    TEST_TRANSFER *Transfer = &Endpoints[Index].Transfers[Which];
    ULONG i, Packet, Done, Offset, When;

    HOST_CHECK_MSG(Transfer->Completed, "%s: transfer %u does not complete", Name, Which);
    for (Packet = 0, i = 0; Packet < Transfer->Block.NumberOfPackets; Packet++)
    {
        PUSBPORT_ISO_BLOCK_PACKET Iso = &Transfer->Block.Packets[Packet];

        When = Transfer->Block.StartFrame * 8 + FirstMicroframe + Packet * Period;
        for (Done = 0; Done < Iso->Length;)
        {
            Offset = FirstOffset + Iso->Offset + Done;
            while (i < BusCount && (Bus[i].Device != 5 + Index || Bus[i].Address != DataAddress(Index, Which, Offset)))
                i++;
            if (i == BusCount)
            {
                HOST_CHECK_MSG(0, "%s: byte %u of packet %u of transfer %u does not go out", Name, Done, Packet, Which);
                return;
            }
            HOST_CHECK_MSG(Bus[i].Microframe >= When && Bus[i].Microframe / 8 == When / 8, "%s: packet %u of transfer %u goes out in microframe %u, not %u",
                           Name, Packet, Which, Bus[i].Microframe, When);
            HOST_CHECK(Bus[i].Length);
            Done += Bus[i].Length;
        }
        HOST_CHECK_MSG(Done == Iso->Length, "%s: packet %u sends %u bytes for %u", Name, Packet, Done, Iso->Length);
        HOST_CHECK_MSG(Iso->Status == USBD_STATUS_SUCCESS && Iso->ActualLength == Iso->Length, "%s: packet %u of transfer %u: status %x, %u bytes", Name,
                       Packet, Which, Iso->Status, Iso->ActualLength);
    }
}

static VOID TestSplitOut(const char *Name, ULONG Packets, ULONG Bytes, ULONG FirstOffset, UCHAR Start)
{
    ULONG i, First;

    Reset();
    HOST_CHECK_MSG(Open(0, FALSE, UsbFullSpeed, 1023, 1, Start, 0, 0) == MP_STATUS_SUCCESS, "%s: the endpoint does not open", Name);
    for (i = 0; i < TRANSFERS; i++)
        HOST_CHECK_MSG(Submit(0, i, Packets, Bytes, FirstOffset, FALSE) == MP_STATUS_SUCCESS, "%s: transfer %u is refused", Name, i);
    HOST_CHECK_MSG(Registers.HcCommand.PeriodicEnable, "%s: the periodic schedule is off", Name);
    First = Endpoints[0].Transfers[0].Block.StartFrame;
    HOST_CHECK_MSG(First > FIRST_FRAME + 1 && First < FIRST_FRAME + 20, "%s: the first transfer starts in frame %u", Name, First);
    RunFrames(First - Frame() + TRANSFERS * Packets);
    HOST_CHECK_MSG(Interrupts == TRANSFERS, "%s: %u interrupts for %u transfers", Name, Interrupts, TRANSFERS);
    for (i = 0; i < TRANSFERS; i++)
    {
        HOST_CHECK_MSG(Endpoints[0].Transfers[i].Block.StartFrame == First + i * Packets, "%s: transfer %u does not follow the one before it", Name, i);
        HOST_CHECK(Endpoints[0].Transfers[i].Completed == i + 1 && Endpoints[0].Transfers[i].Length == Packets * Bytes);
        CheckSent(Name, 0, i, 8, 0, FirstOffset);
    }
    CheckScheduleEmpty(Name);
}

static VOID TestSplitIn(ULONG Status, ULONG Length, USBD_STATUS Expected)
{
    TEST_TRANSFER *Transfer = &Endpoints[0].Transfers[0];
    ULONG i;

    Reset();
    ReceiveLength = Length;
    ReceiveStatus = Status;
    HOST_CHECK(Open(0, TRUE, UsbFullSpeed, 100, 1, 0x02, 0x38, 0) == MP_STATUS_SUCCESS);
    HOST_CHECK(Submit(0, 0, 5, 100, 4000, TRUE) == MP_STATUS_SUCCESS);
    RunFrames(10);
    HOST_CHECK_MSG(Transfer->Completed && Transfer->Length == (Expected ? 0 : 5 * Length), "receive status %02x: %u bytes came in", Status, Transfer->Length);
    for (i = 0; i < 5; i++)
    {
        HOST_CHECK_MSG(Transfer->Block.Packets[i].Status == Expected, "receive status %02x: packet %u has status %x", Status, i, Transfer->Block.Packets[i].Status);
        HOST_CHECK(Transfer->Block.Packets[i].ActualLength == (Expected ? 0 : Length));
        HOST_CHECK(Bus[i].Address == DataAddress(0, 0, 4000 + 100 * i) && Bus[i].Length == 100);
    }
}

static VOID TestHighSpeed(BOOLEAN Input, ULONG Bytes, ULONG Period, UCHAR Start, ULONG Packets, ULONG FirstOffset)
{
    char Name[64];
    ULONG i, First, FirstMicroframe;

    snprintf(Name, sizeof(Name), "high speed, %u bytes every %u, %s", Bytes, Period, Input ? "in" : "out");
    Reset();
    ReceiveLength = Bytes;
    HOST_CHECK_MSG(Open(0, Input, UsbHighSpeed, Bytes, Period, Start, 0, 0) == MP_STATUS_SUCCESS, "%s: the endpoint does not open", Name);
    for (i = 0; i < 2; i++)
        HOST_CHECK_MSG(Submit(0, i, Packets, Bytes, FirstOffset, Input) == MP_STATUS_SUCCESS, "%s: transfer %u is refused", Name, i);
    First = Endpoints[0].Transfers[0].Block.StartFrame;
    HOST_CHECK(First > FIRST_FRAME + 1 && First < FIRST_FRAME + 20);
    HOST_CHECK_MSG(Endpoints[0].Transfers[1].Block.StartFrame == First + Packets * Period / 8, "%s: the second transfer does not follow", Name);
    RunFrames(First - Frame() + Packets * Period / 8 * 2);
    HOST_CHECK(Interrupts == 2);
    for (FirstMicroframe = 0; Period > 1 && !(Start >> FirstMicroframe & 1); FirstMicroframe++);
    for (i = 0; i < 2; i++)
        CheckSent(Name, 0, i, Period, FirstMicroframe, FirstOffset);
    CheckScheduleEmpty(Name);
}

/* A stream that ran dry starts again after the current frame, not where it left off */
static VOID TestUnderrun(VOID)
{
    Reset();
    HOST_CHECK(Open(0, FALSE, UsbFullSpeed, 192, 1, 0x03, 0, 0) == MP_STATUS_SUCCESS);
    HOST_CHECK(Submit(0, 0, 5, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    RunFrames(40);
    HOST_CHECK(Submit(0, 1, 5, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    HOST_CHECK_MSG(Endpoints[0].Transfers[1].Block.StartFrame > Frame() + 1, "after a pause: the transfer starts in the past");
    RunFrames(10);
    CheckSent("after a pause", 0, 1, 8, 0, 0);
}

/* Descriptors come back in the frame the controller still walks, and the frame number passes what the frame list holds */
static ULONG Streamed;

static VOID SubmitMore(VOID)
{
    ULONG i;

    PollAll();
    for (i = 0; i < 2; i++)
    {
        if (!Endpoints[0].Transfers[i].Completed)
            continue;
        HOST_CHECK_MSG(Endpoints[0].Transfers[i].Length == 5 * 192, "a long stream loses %u bytes", 5 * 192 - Endpoints[0].Transfers[i].Length);
        if (Submit(0, i, 5, 192, 0, FALSE) == MP_STATUS_SUCCESS)
            Streamed++;
        else
            Endpoints[0].Transfers[i].Completed = 1;
    }
}

static VOID TestLongStream(VOID)
{
    ULONG First, i;

    Reset();
    HOST_CHECK(Open(0, FALSE, UsbFullSpeed, 192, 1, 0x03, 0, 16 * ISO_TD_BYTES) == MP_STATUS_SUCCESS);
    HOST_CHECK(Submit(0, 0, 5, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    HOST_CHECK(Submit(0, 1, 5, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    First = Endpoints[0].Transfers[0].Block.StartFrame;
    Software = SubmitMore;
    Streamed = 0;
    RunFrames(5000);
    HOST_CHECK_MSG(Streamed > 990, "a long stream sends %u transfers", Streamed);
    for (i = 0; i < LOG; i++)
    {
        HOST_CHECK_MSG(Bus[i].Microframe == (First + i / 2) * 8 + i % 2, "a long stream leaves frame %u empty", First + i / 2);
        if (Bus[i].Microframe != (First + i / 2) * 8 + i % 2)
            break;
    }
}

static VOID TestRefused(VOID)
{
    Reset();
    HOST_CHECK(Open(0, FALSE, UsbFullSpeed, 192, 1, 0x03, 0, 16 * ISO_TD_BYTES) == MP_STATUS_SUCCESS);
    HOST_CHECK(Submit(0, 0, 17, 192, 0, FALSE) == MP_STATUS_FAILURE);
    HOST_CHECK(Submit(0, 0, 10, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    HOST_CHECK(Submit(0, 1, 10, 192, 0, FALSE) == MP_STATUS_NO_RESOURCES);
    HOST_CHECK(Submit(0, 1, 5, 193, 0, FALSE) == MP_STATUS_FAILURE);
    RunFrames(20);
    HOST_CHECK(SubmitAt(0, 1, 5, 192, 0, FALSE, 0, Frame() - 1) == MP_STATUS_FAILURE);
    HOST_CHECK(SubmitAt(0, 1, 5, 192, 0, FALSE, 0, Frame() + 5000) == MP_STATUS_FAILURE);
    HOST_CHECK(SubmitAt(0, 1, 5, 192, 0, FALSE, 0, Frame() + 100) == MP_STATUS_SUCCESS);
    RunFrames(110);
    CheckSent("given frame", 0, 1, 8, 0, 0);
    CheckScheduleEmpty("given frame");
}

/* A transfer completes in the middle of its last frame, when the controller still goes through the descriptor again */
static VOID TestReuse(VOID)
{
    ULONG Last;

    Reset();
    HOST_CHECK(Open(0, FALSE, UsbFullSpeed, 192, 1, 0x03, 0, 8 * ISO_TD_BYTES) == MP_STATUS_SUCCESS);
    HOST_CHECK(Submit(0, 0, 5, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    Last = Endpoints[0].Transfers[0].Block.StartFrame + 4;
    while (!Endpoints[0].Transfers[0].Completed && Frame() <= Last)
    {
        RunMicroframe();
        PollAll();
    }
    HOST_CHECK_MSG(Frame() == Last, "the transfer waits for frame %u to complete", Frame());
    HOST_CHECK_MSG(Submit(0, 1, 8, 192, 0, FALSE) == MP_STATUS_BUSY, "a descriptor of the current frame is used again");
    while (Frame() == Last)
        RunMicroframe();
    HOST_CHECK(Submit(0, 1, 8, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    RunFrames(12);
    CheckSent("descriptors used again", 0, 1, 8, 0, 0);
}

/* The controller never came to these frames, for example because it was stopped */
static VOID TestMissed(VOID)
{
    ULONG i;

    Reset();
    HOST_CHECK(Open(0, FALSE, UsbFullSpeed, 192, 1, 0x03, 0, 16 * ISO_TD_BYTES) == MP_STATUS_SUCCESS);
    HOST_CHECK(Submit(0, 0, 5, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    SetFrame(2000);
    PollAll();
    HOST_CHECK_MSG(Endpoints[0].Transfers[0].Completed && !Endpoints[0].Transfers[0].Length, "a missed transfer stays in the schedule");
    for (i = 0; i < 5; i++)
        HOST_CHECK(Endpoints[0].Transfers[0].Block.Packets[i].Status == USBD_STATUS_ISO_NOT_ACCESSED_BY_HW);
    CheckScheduleEmpty("missed");

    /* The frame number starts over with the controller */
    HOST_CHECK(Submit(0, 0, 5, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    Extension.FrameHighPart = Extension.FrameIndex = 0;
    SetFrame(0);
    PollAll();
    HOST_CHECK(Submit(0, 1, 16, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    RunFrames(20);
    CheckSent("frame number starts over", 0, 1, 8, 0, 0);
}

static VOID TestAbort(ULONG Which)
{
    ULONG i, Expected, Length = 0;

    Reset();
    HOST_CHECK(Open(0, FALSE, UsbFullSpeed, 192, 1, 0x03, 0, 0) == MP_STATUS_SUCCESS);
    HOST_CHECK(Open(1, FALSE, UsbFullSpeed, 192, 1, 0x03, 0, 0) == MP_STATUS_SUCCESS);
    for (i = 0; i < 3; i++)
    {
        HOST_CHECK(Submit(0, i, 20, 192, 0, FALSE) == MP_STATUS_SUCCESS);
        HOST_CHECK(Submit(1, i, 20, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    }
    RunFrames(1);
    RegPacket.SetEndpointState(&Extension, &Endpoints[0].Miniport, USBPORT_ENDPOINT_PAUSED);
    HOST_CHECK(RegPacket.GetEndpointState(&Extension, &Endpoints[0].Miniport) == USBPORT_ENDPOINT_PAUSED);
    BusCount = 0;
    RunFrames(4);
    for (i = 0; i < BusCount; i++)
        HOST_CHECK_MSG(Bus[i].Device == 6, "a paused endpoint still sends");
    HOST_CHECK_MSG(BusCount == 6, "the other endpoint sends %u splits while one is paused", BusCount);
    RegPacket.AbortTransfer(&Extension, &Endpoints[0].Miniport, &Endpoints[0].Transfers[Which].Miniport, &Length);
    HOST_CHECK(Endpoints[0].Transfers[Which].Block.Packets[19].Status == USBD_STATUS_ISO_NOT_ACCESSED_BY_HW);

    /* usbport may free it now */
    memset(&Endpoints[0].Transfers[Which].Miniport, 0xCC, sizeof(Endpoints[0].Transfers[Which].Miniport));
    RegPacket.SetEndpointState(&Extension, &Endpoints[0].Miniport, USBPORT_ENDPOINT_ACTIVE);
    RunFrames(65);
    for (i = 0, Expected = 0; i < 3; i++)
    {
        CheckSent("other endpoint", 1, i, 8, 0, 0);
        if (i == Which)
        {
            HOST_CHECK_MSG(!Endpoints[0].Transfers[i].Completed, "abort: transfer %u completes", i);
            continue;
        }
        HOST_CHECK_MSG(Endpoints[0].Transfers[i].Completed == ++Expected, "abort of transfer %u: transfer %u does not complete", Which, i);
        if (i)
            CheckSent("abort", 0, i, 8, 0, 0);
    }
    for (i = 0; i < BusCount; i++)
        HOST_CHECK_MSG(Bus[i].Device == 6 || (Bus[i].Address - DataAddress(0, Which, 0)) >= 0x01000000 || Bus[i].Microframe / 8 < FIRST_FRAME + 5,
                       "abort of transfer %u: the controller still sends it", Which);
    CheckScheduleEmpty("abort");

    /* The place of an aborted transfer at the end does not leave a hole */
    HOST_CHECK(Submit(0, 0, 20, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    HOST_CHECK(Submit(0, 1, 20, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    RegPacket.AbortTransfer(&Extension, &Endpoints[0].Miniport, &Endpoints[0].Transfers[1].Miniport, &Length);
    HOST_CHECK(Submit(0, 2, 20, 192, 0, FALSE) == MP_STATUS_SUCCESS);
    HOST_CHECK(Endpoints[0].Transfers[2].Block.StartFrame == Endpoints[0].Transfers[0].Block.StartFrame + 20);
    RegPacket.SetEndpointState(&Extension, &Endpoints[0].Miniport, USBPORT_ENDPOINT_REMOVE);
    CheckScheduleEmpty("removed");
}

/* usbport moves endpoints to other microframes when the one before them closes */
static VOID TestRebalance(VOID)
{
    static DECLSPEC_ALIGN(4096) UCHAR QueueBuffer[4096];
    static EHCI_ENDPOINT Interrupt;
    USBPORT_ENDPOINT_PROPERTIES Properties;
    PEHCI_STATIC_QH Head;

    Reset();
    ReceiveLength = 90;
    if (RegPacket.SubmitIsoTransfer)
    {
        HOST_CHECK(Open(0, TRUE, UsbFullSpeed, 100, 1, 0x02, 0x38, 0) == MP_STATUS_SUCCESS);
        Properties = Endpoints[0].Miniport.EndpointProperties;
        Endpoints[0].Start = Properties.InterruptScheduleMask = 0x01;
        Endpoints[0].Complete = Properties.SplitCompletionMask = 0x1C;
        RegPacket.RebalanceEndpoint(&Extension, &Properties, &Endpoints[0].Miniport);
        HOST_CHECK(Submit(0, 0, 5, 100, 0, TRUE) == MP_STATUS_SUCCESS);
        RunFrames(10);
        HOST_CHECK_MSG(Endpoints[0].Transfers[0].Completed && Endpoints[0].Transfers[0].Length == 450, "a moved endpoint receives %u bytes",
                       Endpoints[0].Transfers[0].Length);
    }

    memset(&Properties, 0, sizeof(Properties));
    memset(&Interrupt, 0, sizeof(Interrupt));
    Properties.TransferType = USBPORT_TRANSFER_TYPE_INTERRUPT;
    Properties.DeviceSpeed = UsbFullSpeed;
    Properties.Period = ENDPOINT_INTERRUPT_8ms;
    Properties.ScheduleOffset = 3;
    Properties.MaxPacketSize = Properties.TotalMaxPacketSize = 8;
    Properties.InterruptScheduleMask = 0x01;
    Properties.SplitCompletionMask = 0x1C;
    Properties.BufferVA = (ULONG_PTR)QueueBuffer;
    Properties.BufferPA = 0x10000000;
    Properties.BufferLength = sizeof(QueueBuffer);
    HOST_CHECK(RegPacket.OpenEndpoint(&Extension, &Properties, &Interrupt) == MP_STATUS_SUCCESS);
    Properties.InterruptScheduleMask = 0x02;
    Properties.SplitCompletionMask = 0x38;
    RegPacket.RebalanceEndpoint(&Extension, &Properties, &Interrupt);
    Head = Extension.PeriodicHead[ENDPOINT_INTERRUPT_8ms - 1 + 3];
    HOST_CHECK_MSG(Head->NextHead != Interrupt.QH, "an endpoint that is not active enters the schedule when it moves");
    if (Head->NextHead == Interrupt.QH)
        return;
    RegPacket.SetEndpointState(&Extension, &Interrupt, USBPORT_ENDPOINT_ACTIVE);
    HOST_CHECK(Head->NextHead == Interrupt.QH);
    HOST_CHECK_MSG(Interrupt.QH->sqh.HwQH.EndpointCaps.InterruptMask == 0x02 && Interrupt.QH->sqh.HwQH.EndpointCaps.SplitCompletionMask == 0x38,
                   "a moved interrupt endpoint keeps its microframes %02x and %02x", Interrupt.QH->sqh.HwQH.EndpointCaps.InterruptMask,
                   Interrupt.QH->sqh.HwQH.EndpointCaps.SplitCompletionMask);

    Properties.Period = ENDPOINT_INTERRUPT_1ms;
    Properties.ScheduleOffset = 0;
    Properties.InterruptScheduleMask = 0x10;
    Properties.SplitCompletionMask = 0xC1;
    RegPacket.RebalanceEndpoint(&Extension, &Properties, &Interrupt);
    HOST_CHECK_MSG(Extension.PeriodicHead[0]->NextHead == Interrupt.QH && Head->NextHead != Interrupt.QH, "an endpoint with a new period keeps its old place");
    HOST_CHECK(Interrupt.QH->sqh.HwQH.EndpointCaps.InterruptMask == 0x10 && Interrupt.QH->sqh.HwQH.EndpointCaps.SplitCompletionMask == 0xC1);
}

int main(void)
{
    Reset();
    HOST_CHECK_MSG(RegPacket.SubmitIsoTransfer != NULL, "the miniport takes no isochronous transfers, so usbport refuses their endpoints");
    TestRebalance();
    if (RegPacket.SubmitIsoTransfer != NULL)
    {
        TestSplitOut("sound", 5, 192, 0, 0x03);
        TestSplitOut("one start split", 5, 188, 100, 0x01);
        TestSplitOut("silence", 5, 0, 0, 0x01);
        TestSplitOut("packets across pages", 20, 1023, 3900, 0x3F);
        TestSplitIn(0, 90, USBD_STATUS_SUCCESS);
        TestSplitIn(0, 0, USBD_STATUS_SUCCESS);
        TestSplitIn(EHCI_TOKEN_STATUS_TRANSACTION_ERROR, 0, USBD_STATUS_XACT_ERROR);
        TestSplitIn(EHCI_TOKEN_STATUS_MISSED_MICROFRAME, 0, USBD_STATUS_XACT_ERROR);
        TestSplitIn(EHCI_TOKEN_STATUS_HALTED, 0, USBD_STATUS_XACT_ERROR);
        TestSplitIn(EHCI_TOKEN_STATUS_BABBLE_DETECTED, 0, USBD_STATUS_BABBLE_DETECTED);
        TestSplitIn(EHCI_TOKEN_STATUS_DATA_BUFFER_ERROR, 0, USBD_STATUS_DATA_BUFFER_ERROR);
        TestHighSpeed(FALSE, 196, 1, 0x01, 40, 0);
        TestHighSpeed(FALSE, 3072, 1, 0x01, 64, 4095);
        TestHighSpeed(TRUE, 3072, 1, 0x01, 64, 4095);
        TestHighSpeed(FALSE, 1000, 2, 0x02, 40, 1234);
        TestHighSpeed(TRUE, 1000, 4, 0x04, 40, 1234);
        TestHighSpeed(FALSE, 1000, 8, 0x80, 10, 4000);
        TestHighSpeed(FALSE, 1000, 32, 0x40, 10, 4000);
        TestUnderrun();
        TestLongStream();
        TestRefused();
        TestReuse();
        TestMissed();
        TestAbort(0);
        TestAbort(1);
        TestAbort(2);
    }
    return HOST_CHECK_DONE();
}
