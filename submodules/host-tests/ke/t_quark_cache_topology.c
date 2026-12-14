/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Quark SoC X1000 reports its L1 cache although CPUID does not describe it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/procinfo.c"
#include <hostrt.h>

static ULONG MaxLeaf;

VOID __cpuidex(int CpuInfo[4], int Function, int SubFunction)
{
    (void)SubFunction;
    RtlZeroMemory(CpuInfo, 4 * sizeof(int));
    if (Function == 0)
    {
        CpuInfo[0] = (int)MaxLeaf;
        CpuInfo[1] = 0x756E6547;
        CpuInfo[3] = 0x49656E69;
        CpuInfo[2] = 0x6C65746E;
    }
    else if (Function == 1 && MaxLeaf >= 1)
    {
        CpuInfo[0] = 0x590;
        CpuInfo[3] = 0x07808141;
    }
    else if (Function == 2 && MaxLeaf >= 2)
    {
        CpuInfo[0] = 0x00000001;
    }
    else if ((ULONG)Function == 0x80000000)
    {
        CpuInfo[0] = (int)0x80000008;
    }
}

int main(void)
{
    static const ULONG Leaves[] = { 2, 7 };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Leaves); Index++)
    {
        KIP_CPU_SAMPLE Sample;

        MaxLeaf = Leaves[Index];
        KipSampleCurrentProcessor(&Sample);
        HOST_CHECK_MSG(Sample.CacheCount == 1, "max leaf %u: %u cache records, expected 1", MaxLeaf, Sample.CacheCount);
        HOST_CHECK(Sample.Valid);
        HOST_CHECK(Sample.Cache[0].Descriptor.Level == 1);
        HOST_CHECK(Sample.Cache[0].Descriptor.Type == CacheUnified);
        HOST_CHECK(Sample.Cache[0].Descriptor.Size == 16 * 1024);
        HOST_CHECK(Sample.Cache[0].Descriptor.LineSize == 16);
        HOST_CHECK(Sample.Cache[0].Descriptor.Associativity == 4);
        HOST_CHECK(Sample.Cache[0].ShareShift == 0);
    }

    return HOST_CHECK_DONE();
}
