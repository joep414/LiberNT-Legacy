/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Addresses the kernel debugger publishes in 64-bit fields
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

#define KdpWireAddress(Address) ((ULONG64)(LONG64)(LONG_PTR)(Address))

static inline
VOID
KdpExceptionRecordToWire(
    _In_ PEXCEPTION_RECORD Record,
    _Out_ PEXCEPTION_RECORD64 Wire)
{
    ULONG Index;

    Wire->ExceptionCode = Record->ExceptionCode;
    Wire->ExceptionFlags = Record->ExceptionFlags;
    Wire->ExceptionRecord = KdpWireAddress(Record->ExceptionRecord);
    Wire->ExceptionAddress = KdpWireAddress(Record->ExceptionAddress);
    Wire->NumberParameters = Record->NumberParameters;
    Wire->__unusedAlignment = 0;

    for (Index = 0; Index < EXCEPTION_MAXIMUM_PARAMETERS; Index++)
        Wire->ExceptionInformation[Index] = KdpWireAddress(Record->ExceptionInformation[Index]);
}

static inline
VOID
KdpWireAddressRange(
    _Inout_ PKDDEBUGGER_DATA64 Block,
    _In_ SIZE_T First,
    _In_ SIZE_T Last)
{
    PULONG64 Slot = (PULONG64)((PUCHAR)Block + First);
    PULONG64 End = (PULONG64)((PUCHAR)Block + Last);

    ASSERT(First <= Last);
    ASSERT((First % sizeof(ULONG64)) == 0);
    ASSERT((Last % sizeof(ULONG64)) == 0);

    for (; Slot <= End; Slot++)
        *Slot = KdpWireAddress((ULONG_PTR)*Slot);
}

#define KdpWireAddressFields(Block, First, Last) \
    KdpWireAddressRange((Block), \
                        FIELD_OFFSET(KDDEBUGGER_DATA64, First), \
                        FIELD_OFFSET(KDDEBUGGER_DATA64, Last))

static inline
VOID
KdpWireDebuggerData(
    _Inout_ PKDDEBUGGER_DATA64 Block)
{
    KdpWireAddressFields(Block, KernBase, SavedContext);
    KdpWireAddressFields(Block, KiCallUserMode, MmPagedPoolInformation);
    KdpWireAddressFields(Block, MmSizeOfPagedPoolInBytes, MmVirtualTranslationBase);
    KdpWireAddressFields(Block, KdPrintCircularBufferPtr, KeLoaderBlock);
    KdpWireAddressFields(Block, IopNumTriageDumpDataBlocks, EtwpDebuggerData);
    KdpWireAddressFields(Block, PteBase, RetpolineStubFunctionTable);
}
