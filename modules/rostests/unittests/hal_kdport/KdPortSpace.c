/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HAL reserves I/O space only for a debugger UART that is an I/O port
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <windef.h>

#ifndef MAXUSHORT
#define MAXUSHORT 0xffff
#endif

#include <kdport.h>

START_TEST(KdPortSpace)
{
    ok(!HalpKdPortInIoSpace(NULL), "no debugger port is taken for an I/O port\n");
    ok(HalpKdPortInIoSpace((PUCHAR)(ULONG_PTR)0x3F8), "COM1 is not an I/O port\n");
    ok(HalpKdPortInIoSpace((PUCHAR)(ULONG_PTR)0x2F8), "COM2 is not an I/O port\n");
    ok(HalpKdPortInIoSpace((PUCHAR)(ULONG_PTR)0xFFF8), "the last I/O port is not an I/O port\n");
    ok(!HalpKdPortInIoSpace((PUCHAR)(ULONG_PTR)0x10000), "an address past the I/O space is taken for an I/O port\n");
    ok(!HalpKdPortInIoSpace((PUCHAR)(ULONG_PTR)0x80001000), "a mapped debugger UART is taken for an I/O port\n");
}
