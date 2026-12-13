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

typedef struct _SERIAL_UART
{
	PUCHAR Base;
	ULONG Length;
	UCHAR RegisterShift;
	BOOLEAN Memory;
} SERIAL_UART, *PSERIAL_UART;

static __inline ULONG
SerialUartOffset(
	IN UCHAR RegisterShift,
	IN ULONG Register)
{
	ASSERT(RegisterShift <= SERIAL_MAX_REGISTER_SHIFT);
	ASSERT(Register < SERIAL_REGISTER_COUNT);
	return Register << RegisterShift;
}

static __inline ULONG
SerialUartSpan(
	IN UCHAR RegisterShift)
{
	return SerialUartOffset(RegisterShift, SERIAL_REGISTER_COUNT - 1) + (1UL << RegisterShift);
}

static __inline BOOLEAN
SerialGetDivisor(
	IN ULONG ClockRate,
	IN ULONG BaudRate,
	OUT PUSHORT Divisor)
{
	static const ULONG StandardRates[] =
	{
		75, 110, 134, 150, 300, 600, 1200, 1800, 2400, 4800, 7200, 9600,
		14400, 19200, 38400, 56000, 57600, 115200
	};
	ULONG Clock = ClockRate / SERIAL_CLOCKS_PER_BIT;
	ULONGLONG Produced, Error;
	ULONG Value;
	ULONG Index;

	if (BaudRate == 0 || BaudRate > Clock)
		return FALSE;

	Value = (ULONG)(((ULONGLONG)Clock + BaudRate / 2) / BaudRate);
	if (Value > MAXUSHORT)
		Value = MAXUSHORT;
	*Divisor = (USHORT)Value;

	for (Index = 0; Index < ARRAYSIZE(StandardRates); Index++)
	{
		if (StandardRates[Index] == BaudRate)
			return TRUE;
	}
	if (Value == MAXUSHORT)
		return TRUE;

	Produced = (ULONGLONG)Value * BaudRate;
	Error = Produced > Clock ? Produced - Clock : Clock - Produced;
	return Error * 1000 <= Produced * 11;
}

static __inline BOOLEAN
SerialPortUsedByDebugger(
	IN BOOLEAN Memory,
	IN ULONGLONG Start,
	IN ULONG Length,
	IN BOOLEAN DebuggerMemory,
	IN ULONGLONG DebuggerAddress)
{
	if (Memory != DebuggerMemory || DebuggerAddress < Start)
		return FALSE;
	return DebuggerAddress - Start < Length;
}

#define SERIAL_NO_REGISTERS MAXULONG

static __inline ULONG
SerialFindRegisterResource(
	IN PCM_PARTIAL_RESOURCE_LIST List)
{
	ULONG Index;

	for (Index = 0; Index < List->Count; Index++)
	{
		UCHAR Type = List->PartialDescriptors[Index].Type;

		if (Type == CmResourceTypePort || Type == CmResourceTypeMemory)
			return Index;
	}
	return SERIAL_NO_REGISTERS;
}
