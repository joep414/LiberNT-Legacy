/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The kernel debugger sign-extends every address it publishes in a 64-bit field
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <wdbgexts.h>

#ifndef ASSERT
#define ASSERT(Expression) ok((Expression), "%s\n", #Expression)
#endif

#include <kdwire.h>

#define TEST_EXCEPTION 0xE0421640
#define HIGH_ADDRESS ((ULONG_PTR)0x80001000)
#define HIGH_WIRE (sizeof(PVOID) == sizeof(ULONG) ? 0xFFFFFFFF80001000ULL : 0x80001000ULL)
#define LOW_ADDRESS ((ULONG_PTR)0x7FFE0000)
#define DATA_FIELD(Data, Field) (*(PULONG64)&(Data).Field)

static
VOID
TestExceptionRecord(VOID)
{
    EXCEPTION_RECORD Record;
    EXCEPTION_RECORD64 Wire;
    ULONG Index;

    ZeroMemory(&Record, sizeof(Record));
    Record.ExceptionCode = TEST_EXCEPTION;
    Record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
    Record.ExceptionRecord = (PEXCEPTION_RECORD)HIGH_ADDRESS;
    Record.ExceptionAddress = (PVOID)HIGH_ADDRESS;
    Record.NumberParameters = 2;
    for (Index = 0; Index < EXCEPTION_MAXIMUM_PARAMETERS; Index++)
        Record.ExceptionInformation[Index] = (Index & 1) ? LOW_ADDRESS : HIGH_ADDRESS;

    FillMemory(&Wire, sizeof(Wire), 0xCC);
    KdpExceptionRecordToWire(&Record, &Wire);

    ok_hex(Wire.ExceptionCode, TEST_EXCEPTION);
    ok_hex(Wire.ExceptionFlags, EXCEPTION_NONCONTINUABLE);
    ok_eq_ulonglong(Wire.ExceptionRecord, HIGH_WIRE);
    ok_eq_ulonglong(Wire.ExceptionAddress, HIGH_WIRE);
    ok_int(Wire.NumberParameters, 2);
    ok_int(Wire.__unusedAlignment, 0);
    for (Index = 0; Index < EXCEPTION_MAXIMUM_PARAMETERS; Index++)
    {
        ok(Wire.ExceptionInformation[Index] == ((Index & 1) ? (ULONG64)LOW_ADDRESS : HIGH_WIRE),
           "ExceptionInformation[%lu] = 0x%I64x\n", Index, Wire.ExceptionInformation[Index]);
    }
}

static
VOID
TestDebuggerData(VOID)
{
    KDDEBUGGER_DATA64 Data;
    KDDEBUGGER_DATA64 Again;

    ZeroMemory(&Data, sizeof(Data));
    Data.Header.OwnerTag = KDBG_TAG;
    Data.Header.Size = sizeof(Data);
    Data.KernBase = HIGH_ADDRESS;
    DATA_FIELD(Data, BreakpointWithStatus) = HIGH_ADDRESS;
    Data.SavedContext = HIGH_ADDRESS;
    Data.ThCallbackStack = 0x8000;
    Data.NextCallback = 0xFFFF;
    Data.FramePointer = 0x8001;
    DATA_FIELD(Data, KiCallUserMode) = HIGH_ADDRESS;
    DATA_FIELD(Data, MmPagedPoolInformation) = HIGH_ADDRESS;
    Data.MmPageSize = 0x80000000ULL;
    DATA_FIELD(Data, MmSizeOfPagedPoolInBytes) = HIGH_ADDRESS;
    DATA_FIELD(Data, MmVirtualTranslationBase) = HIGH_ADDRESS;
    Data.OffsetKThreadNextProcessor = 0x8000;
    Data.SizeEThread = 0xFFFF;
    DATA_FIELD(Data, KdPrintCircularBufferPtr) = HIGH_ADDRESS;
    DATA_FIELD(Data, KeLoaderBlock) = HIGH_ADDRESS;
    Data.SizePcr = 0x8000;
    DATA_FIELD(Data, IopNumTriageDumpDataBlocks) = HIGH_ADDRESS;
    DATA_FIELD(Data, EtwpDebuggerData) = LOW_ADDRESS;
    Data.OffsetKThreadStackLimit = 0x80000000;
    DATA_FIELD(Data, PteBase) = HIGH_ADDRESS;
    DATA_FIELD(Data, RetpolineStubFunctionTable) = HIGH_ADDRESS;
    Data.RetpolineStubFunctionTableSize = 0x80000000;

    KdpWireDebuggerData(&Data);

    ok_hex(Data.Header.OwnerTag, KDBG_TAG);
    ok_int(Data.Header.Size, sizeof(Data));
    ok_eq_ulonglong(Data.KernBase, HIGH_WIRE);
    ok_eq_ulonglong(DATA_FIELD(Data, BreakpointWithStatus), HIGH_WIRE);
    ok_eq_ulonglong(Data.SavedContext, HIGH_WIRE);
    ok_hex(Data.ThCallbackStack, 0x8000);
    ok_hex(Data.NextCallback, 0xFFFF);
    ok_hex(Data.FramePointer, 0x8001);
    ok_eq_ulonglong(DATA_FIELD(Data, KiCallUserMode), HIGH_WIRE);
    ok_eq_ulonglong(DATA_FIELD(Data, MmPagedPoolInformation), HIGH_WIRE);
    ok_eq_ulonglong(Data.MmPageSize, 0x80000000ULL);
    ok_eq_ulonglong(DATA_FIELD(Data, MmSizeOfPagedPoolInBytes), HIGH_WIRE);
    ok_eq_ulonglong(DATA_FIELD(Data, MmVirtualTranslationBase), HIGH_WIRE);
    ok_hex(Data.OffsetKThreadNextProcessor, 0x8000);
    ok_hex(Data.SizeEThread, 0xFFFF);
    ok_eq_ulonglong(DATA_FIELD(Data, KdPrintCircularBufferPtr), HIGH_WIRE);
    ok_eq_ulonglong(DATA_FIELD(Data, KeLoaderBlock), HIGH_WIRE);
    ok_hex(Data.SizePcr, 0x8000);
    ok_eq_ulonglong(DATA_FIELD(Data, IopNumTriageDumpDataBlocks), HIGH_WIRE);
    ok_eq_ulonglong(DATA_FIELD(Data, EtwpDebuggerData), (ULONG64)LOW_ADDRESS);
    ok_hex(Data.OffsetKThreadStackLimit, 0x80000000);
    ok_eq_ulonglong(DATA_FIELD(Data, PteBase), HIGH_WIRE);
    ok_eq_ulonglong(DATA_FIELD(Data, RetpolineStubFunctionTable), HIGH_WIRE);
    ok_hex(Data.RetpolineStubFunctionTableSize, 0x80000000);

    Again = Data;
    KdpWireDebuggerData(&Again);
    ok(memcmp(&Again, &Data, sizeof(Data)) == 0, "A second pass changed the block\n");
}

START_TEST(WireAddresses)
{
    ok_eq_ulonglong(KdpWireAddress(HIGH_ADDRESS), HIGH_WIRE);
    ok_eq_ulonglong(KdpWireAddress(LOW_ADDRESS), (ULONG64)LOW_ADDRESS);
    ok_eq_ulonglong(KdpWireAddress(NULL), 0);

    TestExceptionRecord();
    TestDebuggerData();
}
