/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         Serial port driver
 * FILE:            drivers/bus/serial/legacy.c
 * PURPOSE:         Legacy serial port enumeration
 *
 * PROGRAMMERS:     Hervé Poussineau (hpoussin@reactos.org)
 *                  Mark Junker (mjscod@gmx.de)
 */

#include "serial.h"

#include <debug.h>

UART_TYPE
SerialDetectUartType(
	IN PSERIAL_UART Uart)
{
	UCHAR Lcr, TestLcr;
	UCHAR OldScr, Scr5A, ScrA5;
	BOOLEAN FifoEnabled;
	UCHAR NewFifoStatus;

	Lcr = SerialReadUart(Uart, SER_LCR);
	SerialWriteUart(Uart, SER_LCR, Lcr ^ 0xFF);
	TestLcr = SerialReadUart(Uart, SER_LCR) ^ 0xFF;
	SerialWriteUart(Uart, SER_LCR, Lcr);

	/* Accessing the LCR must work for a usable serial port */
	if (TestLcr != Lcr)
		return UartUnknown;

	/* Ensure that all following accesses are done as required */
	SerialReadUart(Uart, SER_RBR);
	SerialReadUart(Uart, SER_IER);
	SerialReadUart(Uart, SER_IIR);
	SerialReadUart(Uart, SER_LCR);
	SerialReadUart(Uart, SER_MCR);
	SerialReadUart(Uart, SER_LSR);
	SerialReadUart(Uart, SER_MSR);
	SerialReadUart(Uart, SER_SCR);

	/* Test scratch pad */
	OldScr = SerialReadUart(Uart, SER_SCR);
	SerialWriteUart(Uart, SER_SCR, 0x5A);
	Scr5A = SerialReadUart(Uart, SER_SCR);
	SerialWriteUart(Uart, SER_SCR, 0xA5);
	ScrA5 = SerialReadUart(Uart, SER_SCR);
	SerialWriteUart(Uart, SER_SCR, OldScr);

	/* When non-functional, we have a 8250 */
	if (Scr5A != 0x5A || ScrA5 != 0xA5)
		return Uart8250;

	/* Test FIFO type */
	FifoEnabled = (SerialReadUart(Uart, SER_IIR) & 0x80) != 0;
	SerialWriteUart(Uart, SER_FCR, SR_FCR_ENABLE_FIFO);
	NewFifoStatus = SerialReadUart(Uart, SER_IIR) & 0xC0;
	if (!FifoEnabled)
		SerialWriteUart(Uart, SER_FCR, 0);
	switch (NewFifoStatus)
	{
		case 0x00:
			return Uart16450;
		case 0x40:
		case 0x80:
			/* Not sure about this but the documentation says that 0x40
			 * indicates an unusable FIFO but my tests only worked
			 * with 0x80 */
			return Uart16550;
	}

	/* FIFO is only functional for 16550A+ */
	return Uart16550A;
}
