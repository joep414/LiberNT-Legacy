/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A release build captures debug output in a small ring that keeps the newest records whole
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef DBG
#define DBG 0
#include "drivers/base/dbgcap/dbgcap.c"
#include <hostrt.h>

#define RECORDS 5000

int main(void)
{
    static UCHAR Ring[DBGCAP_RING_SIZE], Buffer[DBGCAP_RING_SIZE + 64];
    DBGCAP_RECORD Header = { 0 };
    PDBGCAP_RECORD Record;
    ULONG i, Bytes, Offset, Number, Expected = 0, Count = 0, Wrong = 0;
    CHAR Text[64];

    HOST_CHECK_MSG(DBGCAP_RING_SIZE == 64 * 1024, "a release build captures %u bytes", (unsigned)DBGCAP_RING_SIZE);
    KeInitializeSpinLock(&DbgCap.Lock);
    DbgCap.Ring = Ring;
    for (i = 0; i < RECORDS; i++)
    {
        RtlFillMemory(Text, sizeof(Text), (UCHAR)i);
        RtlCopyMemory(Text, &i, sizeof(i));
        DbgCapAppend(&Header, Text, (USHORT)(sizeof(i) + i % (sizeof(Text) - sizeof(i) + 1)));
    }

    Bytes = DbgCapCopyRecords(Buffer, sizeof(Buffer));
    for (Offset = sizeof(DBGCAP_READ_HEADER); Offset < Bytes; Offset += Record->Size)
    {
        Record = (PDBGCAP_RECORD)(Buffer + Offset);
        RtlCopyMemory(&Number, Record->Text, sizeof(Number));
        if (Count++ == 0)
            Expected = Number;
        Wrong += Number != Expected || Record->Length != sizeof(i) + Number % (sizeof(Text) - sizeof(i) + 1);
        Expected++;
    }
    HOST_CHECK(Offset == Bytes && Wrong == 0);
    HOST_CHECK(Expected == RECORDS);
    HOST_CHECK(Count > 0 && Count == ((PDBGCAP_READ_HEADER)Buffer)->Count);
    HOST_CHECK(DbgCap.Dropped == RECORDS - Count);
    return HOST_CHECK_DONE();
}
