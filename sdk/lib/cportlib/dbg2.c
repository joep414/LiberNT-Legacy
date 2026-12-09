/*
 * PROJECT:     LiberNT ComPort Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     16550 serial ports described by the ACPI DBG2 table
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <ntddk.h>
#include <ioaccess.h>
#include <cportlib/cportlib.h>
#include <drivers/serial/ns16550.h>

#define DBG2_PORT_SERIAL        0x8000
#define DBG2_16550_FULL         0x0000
#define DBG2_16550_SUBSET       0x0001
#define DBG2_16550_GAS          0x0012
#define GAS_ACCESS_BYTE         1
#define GAS_ACCESS_DWORD        3
#define DBG2_TIMEOUT_COUNT      (1024 * 200)

static
UCHAR
CpDbg2Read(
    _In_ PCPDBG2PORT Port,
    _In_ ULONG Register)
{
    PUCHAR Address;

    ASSERT(Port->Address != NULL);
    ASSERT(Register <= SCRATCH_REGISTER);

    Address = Port->Address + Register * Port->Width;
    if (!Port->Memory)
        return READ_PORT_UCHAR(Address);

    switch (Port->Width)
    {
        case sizeof(ULONG): return (UCHAR)READ_REGISTER_ULONG((PULONG)Address);
        case sizeof(USHORT): return (UCHAR)READ_REGISTER_USHORT((PUSHORT)Address);
        default: return READ_REGISTER_UCHAR(Address);
    }
}

static
VOID
CpDbg2Write(
    _In_ PCPDBG2PORT Port,
    _In_ ULONG Register,
    _In_ UCHAR Value)
{
    PUCHAR Address;

    ASSERT(Port->Address != NULL);
    ASSERT(Register <= SCRATCH_REGISTER);

    Address = Port->Address + Register * Port->Width;
    if (!Port->Memory)
    {
        WRITE_PORT_UCHAR(Address, Value);
        return;
    }

    switch (Port->Width)
    {
        case sizeof(ULONG): WRITE_REGISTER_ULONG((PULONG)Address, Value); break;
        case sizeof(USHORT): WRITE_REGISTER_USHORT((PUSHORT)Address, Value); break;
        default: WRITE_REGISTER_UCHAR(Address, Value); break;
    }
}

static
BOOLEAN
CpDbg2PortExists(
    _In_ PCPDBG2PORT Port)
{
    UCHAR Saved = CpDbg2Read(Port, SCRATCH_REGISTER);
    BOOLEAN Exists;

    CpDbg2Write(Port, SCRATCH_REGISTER, 0x55);
    Exists = (CpDbg2Read(Port, SCRATCH_REGISTER) == 0x55);
    CpDbg2Write(Port, SCRATCH_REGISTER, 0xAA);
    Exists = Exists && (CpDbg2Read(Port, SCRATCH_REGISTER) == 0xAA);
    CpDbg2Write(Port, SCRATCH_REGISTER, Saved);
    return Exists;
}

/* DBG2 gives no UART clock, so the firmware's baud rate and line settings are kept */
NTSTATUS
NTAPI
CpDbg2Initialize(
    _Out_ PCPDBG2PORT Port,
    _In_opt_ struct _DEBUG_DEVICE_DESCRIPTOR *Device)
{
    PDEBUG_DEVICE_ADDRESS Bar;
    CPDBG2PORT Candidate;
    ULONG Width;
    UCHAR Lcr;

    RtlZeroMemory(Port, sizeof(*Port));
    if (!Device)
        return STATUS_NOT_FOUND;

    Bar = &Device->BaseAddress[0];
    if (Device->NameSpace != KdNameSpaceACPI || Device->PortType != DBG2_PORT_SERIAL ||
        (Device->PortSubtype != DBG2_16550_FULL && Device->PortSubtype != DBG2_16550_SUBSET &&
         Device->PortSubtype != DBG2_16550_GAS) ||
        !Bar->Valid || !Bar->TranslatedAddress ||
        (Bar->Type != CmResourceTypePort && Bar->Type != CmResourceTypeMemory))
    {
        return STATUS_NOT_SUPPORTED;
    }

    if (Bar->Type == CmResourceTypePort)
        Width = sizeof(UCHAR);
    else if (Bar->AccessSize >= GAS_ACCESS_BYTE && Bar->AccessSize <= GAS_ACCESS_DWORD)
        Width = 1 << (Bar->AccessSize - GAS_ACCESS_BYTE);
    else
        Width = Bar->BitWidth / 8;

    if (Width != sizeof(UCHAR) && Width != sizeof(USHORT) && Width != sizeof(ULONG))
        return STATUS_NOT_SUPPORTED;

    Candidate.Address = Bar->TranslatedAddress;
    Candidate.Width = Width;
    Candidate.Memory = (Bar->Type == CmResourceTypeMemory);
    ASSERT(!Candidate.Memory || ((ULONG_PTR)Candidate.Address & (Width - 1)) == 0);

    if (!CpDbg2PortExists(&Candidate))
        return STATUS_NOT_FOUND;

    Lcr = CpDbg2Read(&Candidate, LINE_CONTROL_REGISTER);
    if (Lcr & SERIAL_LCR_DLAB)
        CpDbg2Write(&Candidate, LINE_CONTROL_REGISTER, Lcr & ~SERIAL_LCR_DLAB);

    *Port = Candidate;
    return STATUS_SUCCESS;
}

USHORT
NTAPI
CpDbg2GetByte(
    _In_ PCPDBG2PORT Port,
    _Out_ PUCHAR Byte,
    _In_ BOOLEAN Wait,
    _In_ BOOLEAN Poll)
{
    ULONG LimitCount = Wait ? DBG2_TIMEOUT_COUNT : 1;
    UCHAR Lsr;

    *Byte = 0;
    if (!Port->Address)
        return CP_GET_NODATA;

    while (LimitCount--)
    {
        Lsr = CpDbg2Read(Port, LINE_STATUS_REGISTER);
        if (Lsr == 0xFF || !(Lsr & SERIAL_LSR_DR))
            continue;

        if (Lsr & (SERIAL_LSR_OE | SERIAL_LSR_PE | SERIAL_LSR_FE))
        {
            (VOID)CpDbg2Read(Port, RECEIVE_BUFFER_REGISTER);
            return CP_GET_ERROR;
        }

        if (Poll)
            return CP_GET_SUCCESS;

        *Byte = CpDbg2Read(Port, RECEIVE_BUFFER_REGISTER);
        return CP_GET_SUCCESS;
    }

    return CP_GET_NODATA;
}

VOID
NTAPI
CpDbg2PutByte(
    _In_ PCPDBG2PORT Port,
    _In_ UCHAR Byte)
{
    ULONG Spins;

    if (!Port->Address)
        return;

    for (Spins = 0; Spins < DBG2_TIMEOUT_COUNT; Spins++)
    {
        if (CpDbg2Read(Port, LINE_STATUS_REGISTER) & SERIAL_LSR_THRE)
            break;

        YieldProcessor();
    }

    CpDbg2Write(Port, TRANSMIT_HOLDING_REGISTER, Byte);
}
