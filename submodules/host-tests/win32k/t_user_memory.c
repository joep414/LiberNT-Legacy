/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Memory that GDI allocates in a 32-bit process lies where that process can reach it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/mem.c"
#include "subsystems/win/win32k/gdi/ntgdi/gdipool.c"
#include <hostrt.h>
#include <stdlib.h>

static BOOLEAN Wow64;
static ULONG_PTR AskedZeroBits;
static LONG Blocks;

PVOID NTAPI PsGetCurrentProcessWow64Process(VOID)
{
    return Wow64 ? &Wow64 : NULL;
}

NTSTATUS NTAPI ZwAllocateVirtualMemory(HANDLE ProcessHandle, PVOID *BaseAddress, ULONG_PTR ZeroBits, PSIZE_T RegionSize,
                                       ULONG AllocationType, ULONG Protect)
{
    AskedZeroBits = ZeroBits;
    *BaseAddress = malloc(*RegionSize);
    Blocks++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwFreeVirtualMemory(HANDLE ProcessHandle, PVOID *BaseAddress, PSIZE_T RegionSize, ULONG FreeType)
{
    free(*BaseAddress);
    Blocks--;
    return STATUS_SUCCESS;
}

static void Check(ULONG_PTR Expected)
{
    GDI_POOL Pool = { 0 };
    PGDI_POOL_SECTION Section;
    PVOID Block;

    Pool.cSlotsPerSection = 32;
    AskedZeroBits = 1;
    Block = EngAllocUserMem(100, 'tseT');
    HOST_CHECK_MSG(Block && AskedZeroBits == Expected, "driver memory: %#llx", (ULONGLONG)AskedZeroBits);
    EngFreeUserMem(Block);

    AskedZeroBits = 1;
    Section = GdiPoolAllocateSection(&Pool);
    HOST_CHECK_MSG(Section && AskedZeroBits == Expected, "object attributes: %#llx", (ULONGLONG)AskedZeroBits);
    GdiPoolDeleteSection(&Pool, Section);
    HOST_CHECK(Blocks == 0);
}

int main(void)
{
    Check(0);
    Wow64 = TRUE;
    Check(0x7fffffff);
    return HOST_CHECK_DONE();
}
