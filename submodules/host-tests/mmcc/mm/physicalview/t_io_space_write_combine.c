/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only a write-combined mapping of I/O space that succeeded prepares its physical range
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntio.c"
#include <hostrt.h>
#include "protection_from_win32.h"

#define DEVICE_MEMORY 0xE0000000ULL
#define DEVICE_BYTES 0x800000

static NTSTATUS MapStatus;
static MI_CACHE_TYPE MappedAs;
static ULONG Prepared;

NTSTATUS
MiMapIoSpace(PMI_SYSTEM System, ULONG64 PhysicalAddress, ULONG64 Bytes, MI_CACHE_TYPE CacheType, ULONG Protection,
             PULONG64 VirtualAddress)
{
    HOST_CHECK(PhysicalAddress == DEVICE_MEMORY && Bytes == DEVICE_BYTES);
    HOST_CHECK(Prepared == 0);
    MappedAs = CacheType;
    *VirtualAddress = 0x10000;
    return MapStatus;
}

VOID
MiArchPrepareWriteCombine(ULONG64 PhysicalAddress, ULONG64 Bytes)
{
    HOST_CHECK(PhysicalAddress == DEVICE_MEMORY && Bytes == DEVICE_BYTES);
    Prepared++;
}

static VOID
Check(const char *Case, MEMORY_CACHING_TYPE Type, NTSTATUS Status, MI_CACHE_TYPE Expected, ULONG ExpectedPrepared)
{
    PHYSICAL_ADDRESS Address;
    PVOID Mapping;

    Address.QuadPart = DEVICE_MEMORY;
    MapStatus = Status;
    Prepared = 0;
    Mapping = MmMapIoSpace(Address, DEVICE_BYTES, Type);
    HOST_CHECK_MSG(Mapping == (NT_SUCCESS(Status) ? (PVOID)0x10000 : NULL), "%s: returned %p", Case, Mapping);
    HOST_CHECK_MSG(MappedAs == Expected, "%s: mapped as %u", Case, MappedAs);
    HOST_CHECK_MSG(Prepared == ExpectedPrepared, "%s: prepared %u times, expected %u", Case, Prepared, ExpectedPrepared);
}

int
main(void)
{
    Check("write-combined", MmWriteCombined, STATUS_SUCCESS, MiCacheWriteCombined, 1);
    Check("uncached", MmNonCached, STATUS_SUCCESS, MiCacheNone, 0);
    Check("cached", MmCached, STATUS_SUCCESS, MiCacheFull, 0);
    Check("failed", MmWriteCombined, STATUS_INSUFFICIENT_RESOURCES, MiCacheWriteCombined, 0);
    return HOST_CHECK_DONE();
}
