/*
 * PROJECT:     LiberNT serial driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to UART registers in port or memory space
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "serialuart.h"

typedef struct _SERIAL_REGISTERS
{
    PUCHAR Base;
    BOOLEAN Mapped;
    UCHAR Shift;
} SERIAL_REGISTERS, *PSERIAL_REGISTERS;

static __inline UCHAR
SerialReadRegister(PSERIAL_REGISTERS Registers, ULONG Offset)
{
    PUCHAR Address = Registers->Base + SerialUartOffset(Registers->Shift, Offset);

    ASSERT(Registers->Base != NULL);
    if (!Registers->Mapped)
        return READ_PORT_UCHAR(Address);
    if (Registers->Shift == 2)
        return (UCHAR)READ_REGISTER_ULONG((PULONG)Address);
    return READ_REGISTER_UCHAR(Address);
}

static __inline VOID
SerialWriteRegister(PSERIAL_REGISTERS Registers, ULONG Offset, UCHAR Value)
{
    PUCHAR Address = Registers->Base + SerialUartOffset(Registers->Shift, Offset);

    ASSERT(Registers->Base != NULL);
    if (!Registers->Mapped)
        WRITE_PORT_UCHAR(Address, Value);
    else if (Registers->Shift == 2)
        WRITE_REGISTER_ULONG((PULONG)Address, Value);
    else
        WRITE_REGISTER_UCHAR(Address, Value);
}

NTSTATUS
SerialPrepareRegisters(
    PSERIAL_REGISTERS Registers,
    PCM_PARTIAL_RESOURCE_LIST Raw,
    PCM_PARTIAL_RESOURCE_LIST Resources,
    PCM_PARTIAL_RESOURCE_DESCRIPTOR *Interrupt);

VOID
SerialReleaseRegisters(PSERIAL_REGISTERS Registers);
