/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     KeInvalidateAllCaches writes back and invalidates the caches of every processor of any family
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include <hostrt.h>

#define TEST_PROCESSORS 4

#undef KeI386CpuType
#define KeI386CpuType CpuFamily
#define __wbinvd RecordFlush

static USHORT CpuFamily;
static ULONG CurrentProcessor;
static ULONG Flushes[TEST_PROCESSORS];

static VOID RecordFlush(VOID)
{
    Flushes[CurrentProcessor]++;
}

ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Worker, ULONG_PTR Context)
{
    ULONG_PTR Result = 0;

    for (CurrentProcessor = 0; CurrentProcessor < TEST_PROCESSORS; CurrentProcessor++)
        Result = Worker(Context);
    CurrentProcessor = 0;
    return Result;
}

#include TEST_CODE

int main(void)
{
    static const USHORT Families[] = { 5, 6, 15 };
    ULONG i, Processor;

    for (i = 0; i < RTL_NUMBER_OF(Families); i++)
    {
        CpuFamily = Families[i];
        RtlZeroMemory(Flushes, sizeof(Flushes));
        HOST_CHECK_MSG(KeInvalidateAllCaches(), "family %u", CpuFamily);
        for (Processor = 0; Processor < TEST_PROCESSORS; Processor++)
            HOST_CHECK_MSG(Flushes[Processor] == 1, "family %u processor %u flushed %u times", CpuFamily, Processor, Flushes[Processor]);
    }
    return HOST_CHECK_DONE();
}
