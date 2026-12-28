/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A release build keeps a small kernel log, and growing it loses no text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef DBG
#define DBG 0
#define __noop(...) ((void)0)
#include "ntos/kd64/kdoutput.c"
#include <hostrt.h>

CHAR KdPrintDefaultCircularBuffer[KD_DEFAULT_LOG_BUFFER_SIZE];
PCHAR KdPrintCircularBuffer = KdPrintDefaultCircularBuffer;
PCHAR KdPrintWritePointer = KdPrintDefaultCircularBuffer;
ULONG KdPrintBufferSize = sizeof(KdPrintDefaultCircularBuffer);
ULONG KdPrintRolloverCount, KdPrintBufferChanges;
KSPIN_LOCK KdpPrintSpinLock;
BOOLEAN KdEnteredDebugger, KdpPortLocked;
PKPRCB volatile KdpPortOwnerPrcb;

VOID NTAPI KdUpdateDataBlock(VOID)
{
}

static CHAR Letter(ULONG Position)
{
    return (CHAR)('!' + Position % 89);
}

int main(void)
{
    ULONG Total = KD_DEFAULT_LOG_BUFFER_SIZE + 12345, i, Wrong = 0;
    CHAR Text[777];

    for (i = 0; i < Total; i++)
    {
        Text[i % sizeof(Text)] = Letter(i);
        if (i % sizeof(Text) == sizeof(Text) - 1)
            KdpAppendToLog(Text, sizeof(Text));
    }
    KdpAppendToLog(Text, Total % sizeof(Text));

    KdpGrowPrintLog();
    HOST_CHECK_MSG(KdPrintBufferSize == 256 * 1024, "a release build keeps %u bytes", (unsigned)KdPrintBufferSize);
    HOST_CHECK(KdPrintBufferChanges == 1);
    HOST_CHECK(KdPrintWritePointer == KdPrintCircularBuffer + KD_DEFAULT_LOG_BUFFER_SIZE);
    for (i = 0; i < KD_DEFAULT_LOG_BUFFER_SIZE; i++)
        Wrong += KdPrintCircularBuffer[i] != Letter(Total - KD_DEFAULT_LOG_BUFFER_SIZE + i);
    HOST_CHECK(Wrong == 0);

    KdpGrowPrintLog();
    HOST_CHECK(KdPrintBufferChanges == 1);
    return HOST_CHECK_DONE();
}
