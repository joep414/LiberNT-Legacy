/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DMap answers on the device names and requests the Galileo Wiring SDK opens
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winioctl.h>

#ifndef ASSERT
#define ASSERT(Expression) ok((Expression), "%s\n", #Expression)
#endif
#ifndef IN
#define IN
#endif
#ifndef OUT
#define OUT
#endif
#ifndef DEFINE_GUID
#define DEFINE_GUID(Name, ...)
#endif

#include <dmappub.h>
#include <dmaphw.h>

static
VOID
TestAlias(
    const WCHAR *HardwareId,
    ULONG Address,
    const WCHAR *Expected)
{
    WCHAR Alias[DMAP_ALIAS_CHARS];
    ULONG Index;

    ok(DmapBuildAlias(HardwareId, Address, Alias, ARRAYSIZE(Alias)), "Alias for slot %lx not built\n", Address);

    for (Index = 0; Alias[Index] != 0 && Alias[Index] == Expected[Index]; Index++);
    ok(Alias[Index] == Expected[Index], "Alias differs from the published name at character %lu\n", Index);
}

static
VOID
TestPublishedAliases(VOID)
{
    TestAlias(L"PCI\\VEN_8086&DEV_0935&SUBSYS_09358086&REV_10", 0x00150000,
              L"\\DosDevices\\PCI#VEN_8086&DEV_0935&SUBSYS_09358086&REV_10#3&b1bfb68&0&A8#{109b86ad-f53d-4b76-aa5f-821e2ddf2141}");
    TestAlias(L"PCI\\VEN_8086&DEV_0935&SUBSYS_09358086&REV_10", 0x00150001,
              L"\\DosDevices\\PCI#VEN_8086&DEV_0935&SUBSYS_09358086&REV_10#3&b1bfb68&0&A9#{109b86ad-f53d-4b76-aa5f-821e2ddf2141}");
    TestAlias(L"PCI\\VEN_8086&DEV_0934&SUBSYS_09348086&REV_10", 0x00150002,
              L"\\DosDevices\\PCI#VEN_8086&DEV_0934&SUBSYS_09348086&REV_10#3&b1bfb68&0&AA#{109b86ad-f53d-4b76-aa5f-821e2ddf2141}");
}

static
VOID
TestRejectedAliases(VOID)
{
    WCHAR Alias[DMAP_ALIAS_CHARS];
    WCHAR Small[40];
    ULONG Index;

    ok(!DmapBuildAlias(L"ACPI\\INT3488", 0, Alias, ARRAYSIZE(Alias)), "Non-PCI identifier accepted\n");
    ok(!DmapBuildAlias(L"PCI\\VEN_8086&DEV_0935\\X", 0x00150000, Alias, ARRAYSIZE(Alias)), "Two separators accepted\n");
    ok(!DmapBuildAlias(L"PCI\\VEN_8086#DEV_0935", 0x00150000, Alias, ARRAYSIZE(Alias)), "Embedded # accepted\n");
    ok(!DmapBuildAlias(L"PCI\\VEN_8086&DEV_0935&SUBSYS_09358086&REV_10", 0x00150000, Small, ARRAYSIZE(Small)),
       "Truncated alias accepted\n");
    for (Index = 0; Index < ARRAYSIZE(Small) && Small[Index] != 0; Index++);
    ok(Index < ARRAYSIZE(Small), "Truncated alias is not terminated\n");
}

static
VOID
TestSlot(VOID)
{
    ok_hex(DmapPciSlot(0x00150000), 0xA8);
    ok_hex(DmapPciSlot(0x00150001), 0xA9);
    ok_hex(DmapPciSlot(0x00150002), 0xAA);
    ok_hex(DmapPciSlot(0x00000000), 0x00);
    ok_hex(DmapPciSlot(0x001F0007), 0xFF);
}

static
VOID
TestReference(VOID)
{
    ULONG Bar = 0xFFFF;

    ok(DmapParseReference(L"\\0", 2, 2, &Bar) && Bar == 0, "\\0 gave %lu\n", Bar);
    ok(DmapParseReference(L"\\1", 2, 2, &Bar) && Bar == 1, "\\1 gave %lu\n", Bar);
    ok(DmapParseReference(L"0", 1, 1, &Bar) && Bar == 0, "0 gave %lu\n", Bar);
    ok(DmapParseReference(NULL, 0, 1, &Bar) && Bar == 0, "Empty name gave %lu\n", Bar);
    ok(!DmapParseReference(L"\\1", 2, 1, &Bar), "Second BAR of a one-BAR device accepted\n");
    ok(!DmapParseReference(L"\\0", 2, 0, &Bar), "Unstarted device accepted\n");
    ok(!DmapParseReference(NULL, 0, 0, &Bar), "Empty name on unstarted device accepted\n");
    ok(!DmapParseReference(L"\\10", 3, 2, &Bar), "Two-digit reference accepted\n");
    ok(!DmapParseReference(L"\\x", 2, 2, &Bar), "Non-digit reference accepted\n");
    ok(!DmapParseReference(L"\\0\\0", 4, 2, &Bar), "Nested path accepted\n");
}

static
VOID
TestInterface(VOID)
{
    ok_hex(IOCTL_DMAP_MAPMEMORY, 0x04230400);
    ok_hex(IOCTL_DMAP_WRITEPORT, 0x04230404);
    ok_hex(IOCTL_DMAP_READPORT, 0x04230408);
    ok_dec((ULONG)sizeof(DMAP_MAPMEMORY_OUTPUT_BUFFER32), 8);
    ok_dec((ULONG)sizeof(DMAP_MAPMEMORY_OUTPUT_BUFFER), sizeof(PVOID) == 8 ? 16 : 8);

    ok(DmapFits32(0xFFFFF000ULL, 0x1000), "Mapping ending at 4 GB rejected\n");
    ok(!DmapFits32(0xFFFFF000ULL, 0x1001), "Mapping crossing 4 GB accepted\n");
    ok(!DmapFits32(0x100000000ULL, 0x1000), "Mapping above 4 GB accepted\n");
    ok(!DmapFits32(0x1000, 0), "Empty mapping accepted\n");
}

START_TEST(DmapNames)
{
    TestPublishedAliases();
    TestRejectedAliases();
    TestSlot();
    TestReference();
    TestInterface();
}
