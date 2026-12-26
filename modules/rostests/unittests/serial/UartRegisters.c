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
    USHORT Divisor)
{
    USHORT Value = SerialClockDivisor(ClockRate, BaudRate);

    ok(Value == Divisor, "clock %lu, %lu baud: divisor %u, expected %u\n", ClockRate, BaudRate, Value, Divisor);
}

static
VOID
TestDivisors(VOID)
{
    TestDivisor(SERIAL_DEFAULT_CLOCK_RATE, 115200, 1);
    TestDivisor(SERIAL_DEFAULT_CLOCK_RATE, 9600, 12);
    TestDivisor(SERIAL_DEFAULT_CLOCK_RATE, 1200, 96);
    TestDivisor(SERIAL_DEFAULT_CLOCK_RATE, 230400, 0);
    TestDivisor(SERIAL_DEFAULT_CLOCK_RATE, 0, 0);

    TestDivisor(QUARK_HSUART_CLOCK, 2764800, 0x0001);
    TestDivisor(QUARK_HSUART_CLOCK, 921600, 0x0003);
    TestDivisor(QUARK_HSUART_CLOCK, 460800, 0x0006);
    TestDivisor(QUARK_HSUART_CLOCK, 230400, 0x000C);
    TestDivisor(QUARK_HSUART_CLOCK, 115200, 0x0018);
    TestDivisor(QUARK_HSUART_CLOCK, 57600, 0x0030);
    TestDivisor(QUARK_HSUART_CLOCK, 38400, 0x0048);
    TestDivisor(QUARK_HSUART_CLOCK, 19200, 0x0090);
    TestDivisor(QUARK_HSUART_CLOCK, 9600, 0x0120);
    TestDivisor(QUARK_HSUART_CLOCK, 1200, 0x0900);
    TestDivisor(QUARK_HSUART_CLOCK, 300, 0x2400);
    TestDivisor(QUARK_HSUART_CLOCK, 2764801, 0);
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

START_TEST(UartRegisters)
{
    TestOffsets();
    TestDivisors();
    TestDebuggerPort();
}
