/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A view of physical memory has the caching its protection asks for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntsection.c"
#include <hostrt.h>

#define DEVICE_MEMORY 0xE0000000ULL
#define RAM 0x1000ULL

static ULONG Flags, Maps;
static ULONG64 FirstMapped, CombinedBase, CombinedBytes;

static PHYSICAL_MEMORY_DESCRIPTOR Memory = { .NumberOfRuns = 1, .NumberOfPages = 0x1000, .Run = { { 0, 0x1000 } } };
PPHYSICAL_MEMORY_DESCRIPTOR MmPhysicalMemoryBlock = &Memory;

VOID
MiArchPrepareWriteCombine(ULONG64 PhysicalAddress, ULONG64 Bytes)
{
    CombinedBase = PhysicalAddress;
    CombinedBytes = Bytes;
}

NTSTATUS
MiMapFramesUser(PMI_ADDRESS_SPACE Space, const MI_FRAME_NUMBER *Frames, ULONG PageCount, ULONG Protection, ULONG LeafFlags,
                BOOLEAN LockedPages, PULONG64 BaseAddress)
{
    HOST_CHECK(PageCount == 2 && Frames[1] == Frames[0] + 1);
    HOST_CHECK(!LockedPages);
    FirstMapped = Frames[0];
    Flags = LeafFlags;
    Maps++;
    *BaseAddress = 0x10000;
    return STATUS_SUCCESS;
}

static VOID
Check(const char *Case, ULONG64 Physical, ULONG Protect, ULONG Expected)
{
    static MI_ADDRESS_SPACE Space;
    LARGE_INTEGER Offset;
    SIZE_T Size = 2 * PAGE_SIZE;
    PVOID Base = NULL;
    NTSTATUS Status;

    Offset.QuadPart = Physical;
    Maps = 0;
    CombinedBase = CombinedBytes = 0;
    Flags = ~0u;
    Status = MiMapPhysicalView(&Space, &Base, &Offset, &Size, 0, Protect);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Maps == 1 && Base == (PVOID)0x10000, "%s: 0x%08X", Case, Status);
    HOST_CHECK_MSG(FirstMapped == Physical >> PAGE_SHIFT, "%s: maps frame %#llx", Case, (unsigned long long)FirstMapped);
    HOST_CHECK_MSG(Flags == Expected, "%s: %#x, not %#x", Case, Flags, Expected);
    if (Expected == MI_LEAF_WRITECOMBINE && Physical == DEVICE_MEMORY)
        HOST_CHECK_MSG(CombinedBase == Physical && CombinedBytes == 2 * PAGE_SIZE, "%s: prepared %#llx bytes at %#llx", Case,
                       (unsigned long long)CombinedBytes, (unsigned long long)CombinedBase);
    else
        HOST_CHECK_MSG(CombinedBytes == 0, "%s: prepared for write combining", Case);
}

int
main(void)
{
    Check("device memory", DEVICE_MEMORY, PAGE_READWRITE, MI_LEAF_DEVICE);
    Check("uncached device memory", DEVICE_MEMORY, PAGE_READWRITE | PAGE_NOCACHE, MI_LEAF_DEVICE);
    Check("write-combined device memory", DEVICE_MEMORY, PAGE_READWRITE | PAGE_WRITECOMBINE, MI_LEAF_WRITECOMBINE);
    Check("RAM", RAM, PAGE_READWRITE, 0);
    Check("uncached RAM", RAM, PAGE_READWRITE | PAGE_NOCACHE, MI_LEAF_NOCACHE);
    Check("write-combined RAM", RAM, PAGE_READWRITE | PAGE_WRITECOMBINE, MI_LEAF_WRITECOMBINE);
    return HOST_CHECK_DONE();
}
