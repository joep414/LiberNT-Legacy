/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The serial driver addresses and clocks a memory-mapped 16550 such as the Quark X1000 HSUART
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <ndk/rtlfuncs.h>

#ifndef ASSERT
#define ASSERT(Expression) ok((Expression), "%s\n", #Expression)
#endif
#ifndef MAXUSHORT
#define MAXUSHORT 0xffff
#endif
#ifndef IN
#define IN
#define OUT
#endif

#include <serialuart.h>

#define QUARK_HSUART_CLOCK 44236800
#define QUARK_HSUART_SHIFT 2

static
VOID
TestOffsets(VOID)
{
    ok_long(SerialUartOffset(0, 5), 5);
    ok_long(SerialUartOffset(0, 7), 7);
    ok_long(SerialUartSpan(0), 8);

    ok_long(SerialUartOffset(QUARK_HSUART_SHIFT, 0), 0x00);
    ok_long(SerialUartOffset(QUARK_HSUART_SHIFT, 1), 0x04);
    ok_long(SerialUartOffset(QUARK_HSUART_SHIFT, 2), 0x08);
    ok_long(SerialUartOffset(QUARK_HSUART_SHIFT, 3), 0x0C);
    ok_long(SerialUartOffset(QUARK_HSUART_SHIFT, 4), 0x10);
    ok_long(SerialUartOffset(QUARK_HSUART_SHIFT, 5), 0x14);
    ok_long(SerialUartOffset(QUARK_HSUART_SHIFT, 6), 0x18);
    ok_long(SerialUartOffset(QUARK_HSUART_SHIFT, 7), 0x1C);
    ok_long(SerialUartSpan(QUARK_HSUART_SHIFT), 0x20);
}

static
VOID
TestDivisor(
    ULONG ClockRate,
    ULONG BaudRate,
    BOOLEAN Accepted,
    USHORT Divisor)
{
    USHORT Value = 0;

    ok(SerialGetDivisor(ClockRate, BaudRate, &Value) == Accepted,
       "clock %lu, %lu baud: accepted %u\n", ClockRate, BaudRate, !Accepted);
    if (Accepted)
        ok(Value == Divisor, "clock %lu, %lu baud: divisor %u, expected %u\n", ClockRate, BaudRate, Value, Divisor);
}

static
VOID
TestDivisors(VOID)
{
    TestDivisor(SERIAL_DEFAULT_CLOCK_RATE, 115200, TRUE, 1);
    TestDivisor(SERIAL_DEFAULT_CLOCK_RATE, 9600, TRUE, 12);
    TestDivisor(SERIAL_DEFAULT_CLOCK_RATE, 1200, TRUE, 96);
    TestDivisor(SERIAL_DEFAULT_CLOCK_RATE, 230400, FALSE, 0);
    TestDivisor(SERIAL_DEFAULT_CLOCK_RATE, 0, FALSE, 0);

    TestDivisor(QUARK_HSUART_CLOCK, 2764800, TRUE, 0x0001);
    TestDivisor(QUARK_HSUART_CLOCK, 921600, TRUE, 0x0003);
    TestDivisor(QUARK_HSUART_CLOCK, 460800, TRUE, 0x0006);
    TestDivisor(QUARK_HSUART_CLOCK, 230400, TRUE, 0x000C);
    TestDivisor(QUARK_HSUART_CLOCK, 115200, TRUE, 0x0018);
    TestDivisor(QUARK_HSUART_CLOCK, 57600, TRUE, 0x0030);
    TestDivisor(QUARK_HSUART_CLOCK, 38400, TRUE, 0x0048);
    TestDivisor(QUARK_HSUART_CLOCK, 19200, TRUE, 0x0090);
    TestDivisor(QUARK_HSUART_CLOCK, 9600, TRUE, 0x0120);
    TestDivisor(QUARK_HSUART_CLOCK, 1200, TRUE, 0x0900);
    TestDivisor(QUARK_HSUART_CLOCK, 300, TRUE, 0x2400);
    TestDivisor(QUARK_HSUART_CLOCK, 2764801, FALSE, 0);
}

static
VOID
TestDebuggerPort(VOID)
{
    ok(SerialPortUsedByDebugger(FALSE, 0x3F8, 8, FALSE, 0x3F8), "the debugger's I/O port is not recognized\n");
    ok(!SerialPortUsedByDebugger(FALSE, 0x2F8, 8, FALSE, 0x3F8), "another I/O port is taken for the debugger's\n");
    ok(SerialPortUsedByDebugger(TRUE, 0x9000B000ULL, 0x1000, TRUE, 0x9000B000ULL),
       "the debugger's memory-mapped UART is not recognized\n");
    ok(SerialPortUsedByDebugger(TRUE, 0x9000B000ULL, 0x1000, TRUE, 0x9000B014ULL),
       "a register inside the debugger's UART is not recognized\n");
    ok(!SerialPortUsedByDebugger(TRUE, 0x9000B000ULL, 0x1000, TRUE, 0x9000C000ULL),
       "the next memory-mapped UART is taken for the debugger's\n");
    ok(!SerialPortUsedByDebugger(TRUE, 0x9000B000ULL, 0x1000, TRUE, 0x9000A000ULL),
       "the previous memory-mapped UART is taken for the debugger's\n");
    ok(!SerialPortUsedByDebugger(TRUE, 0x3F8, 0x1000, FALSE, 0x3F8),
       "an I/O port is compared with a memory address\n");
}

static
ULONG
FindRegisters(
    ULONG Count,
    const UCHAR *Types)
{
    UCHAR Buffer[FIELD_OFFSET(CM_PARTIAL_RESOURCE_LIST, PartialDescriptors) + 4 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)];
    PCM_PARTIAL_RESOURCE_LIST List = (PCM_PARTIAL_RESOURCE_LIST)Buffer;
    ULONG Index;

    ok(Count <= 4, "too many descriptors: %lu\n", Count);
    ZeroMemory(Buffer, sizeof(Buffer));
    List->Version = 1;
    List->Revision = 1;
    List->Count = Count;
    for (Index = 0; Index < Count; Index++)
        List->PartialDescriptors[Index].Type = Types[Index];
    return SerialFindRegisterResource(List);
}

static
VOID
TestRegisterResource(VOID)
{
    static const UCHAR Legacy[] = { CmResourceTypePort, CmResourceTypeInterrupt };
    static const UCHAR QuarkHsuart[] = { CmResourceTypeMemory, CmResourceTypeMemory, CmResourceTypeInterrupt };
    static const UCHAR InterruptFirst[] = { CmResourceTypeInterrupt, CmResourceTypeMemory };
    static const UCHAR InterruptOnly[] = { CmResourceTypeInterrupt };

    ok_long(FindRegisters(ARRAYSIZE(Legacy), Legacy), 0);
    ok_long(FindRegisters(ARRAYSIZE(QuarkHsuart), QuarkHsuart), 0);
    ok_long(FindRegisters(ARRAYSIZE(InterruptFirst), InterruptFirst), 1);
    ok_long(FindRegisters(ARRAYSIZE(InterruptOnly), InterruptOnly), SERIAL_NO_REGISTERS);
    ok_long(FindRegisters(0, NULL), SERIAL_NO_REGISTERS);
}

START_TEST(UartRegisters)
{
    TestOffsets();
    TestDivisors();
    TestDebuggerPort();
    TestRegisterResource();
}
