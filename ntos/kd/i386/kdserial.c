/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     x86 kernel debugger serial port input and output
 * COPYRIGHT:   Copyright Alex Ionescu
 *              Copyright Hervé Poussineau
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

//#include <cportlib/cportlib.h>
#include <cportlib/uartinfo.h>

static CPDBG2PORT KdpDbg2Port;
static BOOLEAN KdpDbg2Active;

BOOLEAN
NTAPI
KdPortIsComPortNumberValid(
    _In_ ULONG ComPortNumber)
{
    return ComPortNumber > 0 && ComPortNumber <= MAX_COM_PORTS;
}

static
PDEBUG_DEVICE_DESCRIPTOR
KdpGetDebugDevice(VOID)
{
    PLOADER_PARAMETER_EXTENSION Extension;

    if (!KeLoaderBlock || !KeLoaderBlock->Extension)
        return NULL;

    Extension = KeLoaderBlock->Extension;
    if (Extension->Size < RTL_SIZEOF_THROUGH_FIELD(LOADER_PARAMETER_EXTENSION, KdDebugDevice))
        return NULL;

    return Extension->KdDebugDevice;
}

static
BOOLEAN
KdpDbg2Initialize(
    _Inout_ PCPPORT PortInformation)
{
    if (!NT_SUCCESS(CpDbg2Initialize(&KdpDbg2Port, KdpGetDebugDevice())))
        return FALSE;

    PortInformation->Address = KdpDbg2Port.Address;
    PortInformation->BaudRate = 0;
    PortInformation->Flags = CPPORT_FLAG_KEEP_BAUD;
    KdpDbg2Active = TRUE;
    return TRUE;
}

static
BOOLEAN
KdpDbg2InUse(
    _In_ PCPPORT PortInformation)
{
    return KdpDbg2Active && PortInformation->Address == KdpDbg2Port.Address;
}

BOOLEAN
NTAPI
KdPortInitializeEx(
    _In_ PCPPORT PortInformation,
    _In_ ULONG ComPortNumber)
{
    NTSTATUS Status;

    if (ComPortNumber != 0 && KdpDbg2Active)
        return KdpDbg2Initialize(PortInformation);

    Status = CpInitialize(PortInformation,
                          (ComPortNumber == 0 ? PortInformation->Address
                                              : UlongToPtr(BaseArray[ComPortNumber])),
                          (PortInformation->BaudRate == 0 ? DEFAULT_DEBUG_BAUD_RATE
                                                          : PortInformation->BaudRate));
    if (!NT_SUCCESS(Status) && ComPortNumber != 0 && KdpDbg2Initialize(PortInformation))
    {
        HalDisplayString("\r\nKernel Debugger: Using the ACPI DBG2 serial port\r\n\r\n");
        return TRUE;
    }

    if (!NT_SUCCESS(Status))
    {
        HalDisplayString("\r\nKernel Debugger: Serial port not available\r\n\r\n");
        return FALSE;
    }
    else
    {
#ifndef NDEBUG
        int Length;
        CHAR Buffer[82];

        Length = snprintf(Buffer, sizeof(Buffer),
                          "\r\nKernel Debugger: Using COM%lu (Port 0x%p) BaudRate %lu\r\n\r\n",
                          ComPortNumber,
                          PortInformation->Address,
                          PortInformation->BaudRate);
        if (Length == -1)
        {
            Buffer[sizeof(Buffer) - 1] = ANSI_NULL;
        }

        HalDisplayString(Buffer);
#endif

        return TRUE;
    }
}

BOOLEAN
NTAPI
KdPortGetByteEx(
    _In_ PCPPORT PortInformation,
    _Out_ PUCHAR ByteReceived)
{
    if (KdpDbg2InUse(PortInformation))
        return (CpDbg2GetByte(&KdpDbg2Port, ByteReceived, FALSE, FALSE) == CP_GET_SUCCESS);

    return (CpGetByte(PortInformation, ByteReceived, FALSE, FALSE) == CP_GET_SUCCESS);
}

VOID
NTAPI
KdPortPutByteEx(
    _In_ PCPPORT PortInformation,
    _In_ UCHAR ByteToSend)
{
    if (KdpDbg2InUse(PortInformation))
    {
        CpDbg2PutByte(&KdpDbg2Port, ByteToSend);
        return;
    }

    CpPutByte(PortInformation, ByteToSend);
}

VOID
NTAPI
KdPortPutBufferEx(
    _In_ PCPPORT PortInformation,
    _In_ PCCH Buffer,
    _In_ ULONG Length)
{
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
    {
        KdPortPutByteEx(PortInformation, (UCHAR)Buffer[Index]);
    }
}

BOOLEAN
KdpArchKeyboardControllerPresent(VOID)
{
    return TRUE;
}
