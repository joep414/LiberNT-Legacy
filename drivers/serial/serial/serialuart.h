/*
 * PROJECT:     LiberNT Serial driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     16550 register addressing and baud divisor, shared with the unit test
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

#define SERIAL_DEFAULT_CLOCK_RATE 1843200
#define SERIAL_CLOCKS_PER_BIT     16
#define SERIAL_MAX_REGISTER_SHIFT 2
#define SERIAL_REGISTER_COUNT     8

static __inline ULONG
SerialUartOffset(UCHAR RegisterShift, ULONG Register)
{
    ASSERT(RegisterShift <= SERIAL_MAX_REGISTER_SHIFT);
    ASSERT(Register < SERIAL_REGISTER_COUNT);
    return Register << RegisterShift;
}

static __inline ULONG
SerialUartSpan(UCHAR RegisterShift)
{
    ASSERT(RegisterShift <= SERIAL_MAX_REGISTER_SHIFT);
    return (ULONG)SERIAL_REGISTER_COUNT << RegisterShift;
}

/* Returns 0 for a rate that the clock cannot produce */
static __inline USHORT
SerialClockDivisor(ULONG ClockRate, ULONG Rate)
{
    const ULONG Base = ClockRate / SERIAL_CLOCKS_PER_BIT;
    ULONGLONG Divisor, Product, Difference;

    if (!Rate || Rate > Base)
        return 0;
    Divisor = ((ULONGLONG)Base + Rate / 2) / Rate;
    ASSERT(Divisor != 0);
    if (Divisor >= MAXUSHORT)
        return MAXUSHORT;
    Product = Divisor * Rate;
    Difference = Product > Base ? Product - Base : Base - Product;
    if (Rate != 56000 && Difference * 1000 > 11 * Product)
        return 0;
    return (USHORT)Divisor;
}

static __inline BOOLEAN
SerialPortUsedByDebugger(BOOLEAN Memory, ULONGLONG Start, ULONG Length, BOOLEAN DebuggerMemory, ULONGLONG DebuggerAddress)
{
    if (Memory != DebuggerMemory || DebuggerAddress < Start)
        return FALSE;
    return DebuggerAddress - Start < Length;
}
