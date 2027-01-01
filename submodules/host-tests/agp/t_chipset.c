/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Each chipset family is programmed through its own registers and nothing else
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "agp_machine.h"
#include "chipset.c"
#include "intel.c"
#include "via.c"
#include "sis.c"
#include "amd.c"
#include "generic3.c"
#include "config.c"
#include "rate.c"
#include "gart.c"

#define MB  (1024UL * 1024)

static AGP_DEVICE Device;

static ULONG Dword(PUCHAR Config, ULONG Offset)
{
    return *(PULONG)(Config + Offset);
}

static PHYSICAL_ADDRESS ViaTable(VOID)
{
    PHYSICAL_ADDRESS Table;

    if (Dword(TargetConfig, 0x80) == 0x8F)
        Table.QuadPart = Dword(TargetConfig, 0x88) & ~0xFFFUL;
    else
        Table.QuadPart = Dword(TargetConfig, 0x80) == 0x0F ? KEEP_CACHED_TABLE : 0;
    return Table;
}

static PHYSICAL_ADDRESS Generic3Table(VOID)
{
    PHYSICAL_ADDRESS Table;
    ULONG Capability = TargetConfig[0x34];

    Table.QuadPart = (Dword(TargetConfig, Capability + 0x10) & 0x180) == 0x180 ? Dword(TargetConfig, Capability + 0x18) : 0;
    return Table;
}

static PHYSICAL_ADDRESS SisTable(VOID)
{
    PHYSICAL_ADDRESS Table;

    if ((TargetConfig[0x94] & 3) != 3)
        Table.QuadPart = 0;
    else
        Table.QuadPart = TargetConfig[0x98] == 2 ? Dword(TargetConfig, 0x90) : KEEP_CACHED_TABLE;
    TargetConfig[0x98] = 0;
    return Table;
}

static PHYSICAL_ADDRESS AmdTable(VOID)
{
    PHYSICAL_ADDRESS Table;
    PULONG Directory = (PULONG)FrameData(*(PULONG)&Mmio[4]);

    Table.QuadPart = 0;
    if (Directory != NULL && (Mmio[2] & 4) && (TargetConfig[0xAC] & 1))
        Table.QuadPart = (Directory[APERTURE_BASE >> 22] & 1) ? Directory[APERTURE_BASE >> 22] & ~0xFFFUL : 0;
    return Table;
}

static PHYSICAL_ADDRESS Amd64Table(VOID)
{
    PHYSICAL_ADDRESS Table;
    ULONG i;

    Table.QuadPart = KEEP_CACHED_TABLE;
    for (i = 0; i < NorthCount; i++)
    {
        if (!(NorthConfig[i][0x9C] & 1))
            return Table;
    }
    Table.QuadPart = (Dword(NorthConfig[0], 0x90) & 0x31) == 1 ? (ULONG64)(Dword(NorthConfig[0], 0x98) & ~0xFUL) << 8 : 0;
    for (i = 0; i < NorthCount; i++)
    {
        HOST_CHECK(Dword(NorthConfig[i], 0x98) == Dword(NorthConfig[0], 0x98));
        HOST_CHECK((Dword(NorthConfig[i], 0x90) & 0x31) == 1);
        NorthConfig[i][0x9C] &= ~1;
    }
    return Table;
}

static VOID CheckWrites(const UCHAR *Allowed, ULONG Count, PCSTR Name)
{
    ULONG i, j;

    for (i = 0; i < WriteCount; i++)
    {
        for (j = 0; j < Count && Allowed[j] != Writes[i].Offset; j++)
            ;
        HOST_CHECK_MSG(j != Count, "%s writes %x to register %x", Name, Writes[i].Value, Writes[i].Offset);
    }
}

static VOID Run(ULONG Pages, ULONG EntryFlags, PCSTR Name)
{
    HOST_CHECK_MSG(AgpStartAperture(&Device) == STATUS_SUCCESS, "%s", Name);
    HOST_CHECK_MSG(Device.AperturePages == Pages, "%s: %u pages instead of %u", Name, Device.AperturePages, Pages);
    HOST_CHECK_MSG((Device.ScratchEntry & 0xFFF) == EntryFlags, "%s", Name);
}

static VOID Finish(PCSTR Name)
{
    AgpStopAperture(&Device);
    HOST_CHECK_MSG(FramesInUse == 0 && Mappings == 0, "%s", Name);
}

static VOID TestIntel(VOID)
{
    static const struct { USHORT Id; UCHAR ErrorOffset; UCHAR ErrorValue; } Chips[] =
    {
        { 0x7180, 0x92, 0x07 }, { 0x7190, 0x92, 0x07 }, { 0x71A0, 0x92, 0x07 }, { 0x1130, 0, 0 },
        { 0x2500, 0xC8, 0xFF }, { 0x2501, 0xC8, 0xFF }, { 0x3575, 0, 0 }, { 0x1A21, 0xC9, 0xC0 },
        { 0x1A30, 0xC8, 0xFF }, { 0x2530, 0xC8, 0xFF }, { 0x2531, 0xC8, 0xFF }, { 0x2550, 0xC8, 0xFF },
        { 0x255D, 0xC8, 0xFF }, { 0x2560, 0xC8, 0xFF }, { 0x2570, 0xC8, 0xFF }, { 0x2578, 0xC8, 0xFF },
        { 0x3340, 0xC8, 0xFF }, { 0x3580, 0, 0 },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Chips); i++)
    {
        UCHAR Allowed[] = { 0x10, 0x51, 0xB0, 0xB8, Chips[i].ErrorOffset ? Chips[i].ErrorOffset : 0x51 };
        CHAR Name[16];

        sprintf(Name, "8086:%04x", Chips[i].Id);
        ResetMachine(&Device, 0x8086, Chips[i].Id, 64 * MB);
        HOST_CHECK_MSG(Device.Backend == &AgpIntelBackend, "%s", Name);
        if (Device.Backend == NULL)
            continue;
        TargetConfig[0x50] = 0x5A;
        TargetConfig[0x51] = 0x04;
        TableLocator = IntelTable;
        Run(64 * MB / PAGE_SIZE, 0x17, Name);
        CheckWrites(Allowed, sizeof(Allowed), Name);
        HOST_CHECK_MSG(TargetConfig[0x50] == 0x5A && TargetConfig[0x51] == 0x06, "%s", Name);
        if (Chips[i].ErrorOffset)
            HOST_CHECK_MSG(TargetConfig[Chips[i].ErrorOffset] == Chips[i].ErrorValue, "%s", Name);
        if (Chips[i].Id == 0x1130)
            HOST_CHECK(Device.TablePhysical.QuadPart + Device.AperturePages * sizeof(ULONG) <= 0x20000000);
        Finish(Name);
        HOST_CHECK_MSG(TargetConfig[0x51] == 0x04 && !(TargetConfig[0xB0] & 0x80), "%s", Name);
    }

    ResetMachine(&Device, 0x8086, 0x7190, 64 * MB);
    *(PULONG)&TargetConfig[0xB0] = 0x2000;
    TableLocator = IntelTable;
    Run(64 * MB / PAGE_SIZE, 0x17, "8086:7190");
    HOST_CHECK((Dword(TargetConfig, 0xB0) & 0xA000) == 0xA000);
    Finish("8086:7190");
}

static VOID TestVia(VOID)
{
    static const UCHAR Allowed[] = { 0x80, 0x88 };
    static const UCHAR Allowed3[] = { 0x90, 0x98 };

    ResetMachine(&Device, 0x1106, 0x0691, 128 * MB);
    TargetConfig[0x84] = 0x80;
    TableLocator = ViaTable;
    Run(128 * MB / PAGE_SIZE, 0, "1106:0691");
    CheckWrites(Allowed, sizeof(Allowed), "1106:0691");
    HOST_CHECK(Dword(TargetConfig, 0x80) == 0x0F && Dword(TargetConfig, 0x88) == (Device.TablePhysical.LowPart | 3));
    Finish("1106:0691");
    HOST_CHECK(Dword(TargetConfig, 0x80) == 0 && Dword(TargetConfig, 0x88) == 0);

    ResetMachine(&Device, 0x1106, 0x3189, 128 * MB);
    SetCapability(TargetConfig, 0x80, 3, 5, 0x1F000A1B);
    Device.Capability = 0x80;
    Device.Major = 3;
    Device.Minor = 5;
    *(PUSHORT)&TargetConfig[0x94] = 0xF20;
    TableLocator = Generic3Table;
    Run(128 * MB / PAGE_SIZE, 0, "1106:3189");
    CheckWrites(Allowed3, sizeof(Allowed3), "1106:3189");
    Finish("1106:3189");
    HOST_CHECK(Dword(TargetConfig, 0x90) == 0);

    ResetMachine(&Device, 0x1106, 0x3189, 128 * MB);
    Device.Major = 3;
    Device.Minor = 5;
    TargetConfig[0xFD] = 2;
    TargetConfig[0x84] = 0x80;
    TableLocator = ViaTable;
    Run(128 * MB / PAGE_SIZE, 0, "1106:3189 in version 2 mode");
    Finish("1106:3189 in version 2 mode");
}

static VOID TestSis(VOID)
{
    static const UCHAR Allowed[] = { 0x90, 0x94, 0x97, 0x98 };

    ResetMachine(&Device, 0x1039, 0x0630, 32 * MB);
    TargetConfig[0x94] = 0x34;
    TableLocator = SisTable;
    Run(32 * MB / PAGE_SIZE, 0, "1039:0630");
    CheckWrites(Allowed, sizeof(Allowed), "1039:0630");
    HOST_CHECK(TargetConfig[0x94] == 0x37 && TargetConfig[0x97] == 0x05);
    Finish("1039:0630");
    HOST_CHECK(TargetConfig[0x94] == 0x34 && TargetConfig[0x97] == 0);

    ResetMachine(&Device, 0x1039, 0x0746, 64 * MB);
    SetCapability(TargetConfig, 0xC0, 3, 5, 0x1F000A1B);
    Device.Capability = 0xC0;
    Device.Major = 3;
    Device.Minor = 5;
    *(PUSHORT)&TargetConfig[0xD4] = 0xF30;
    TableLocator = Generic3Table;
    Run(64 * MB / PAGE_SIZE, 0, "1039:0746");
    Finish("1039:0746");
}

static VOID TestAmd(VOID)
{
    static const UCHAR Allowed[] = { 0xAC, 0xB0, 0xB2 };
    PULONG Directory;
    ULONG i, Wrong = 0;

    ResetMachine(&Device, 0x1022, 0x7006, 64 * MB);
    *(PULONG)&TargetConfig[0x14] = MMIO_BASE | 8;
    TargetConfig[0xAC] = 0x02;
    TableLocator = AmdTable;
    Run(64 * MB / PAGE_SIZE, 1, "1022:7006");
    CheckWrites(Allowed, sizeof(Allowed), "1022:7006");
    HOST_CHECK(TargetConfig[0xAC] == 0x03 && TargetConfig[0xB0] == 0x80 && TargetConfig[0xB2] == 0x02);
    Directory = (PULONG)FrameData(*(PULONG)&Mmio[4]);
    HOST_CHECK(Directory != NULL);
    for (i = 0; Directory != NULL && i < 1024; i++)
    {
        ULONG Index = i - (APERTURE_BASE >> 22);

        Wrong += Directory[i] != (Index < 16 ? (Device.TablePhysical.LowPart + Index * PAGE_SIZE) | 1 : 0);
    }
    HOST_CHECK_MSG(Wrong == 0, "%u wrong directory entries", Wrong);
    Finish("1022:7006");
    HOST_CHECK(!(Mmio[2] & 4) && TargetConfig[0xB0] == 0);
}

static VOID TestAmd64(VOID)
{
    ULONG i;

    ResetMachine(&Device, 0x1022, 0x7454, 64 * MB);
    NorthCount = 2;
    for (i = 0; i < NorthCount; i++)
    {
        *(PULONG)NorthConfig[i] = 0x11031022;
        *(PULONG)&NorthConfig[i][0x90] = 0x02 | 0x30 | 0x40;
        *(PULONG)&NorthConfig[i][0x94] = APERTURE_BASE >> 25;
    }
    TableLocator = Amd64Table;
    Run(64 * MB / PAGE_SIZE, 3, "1022:7454");
    HOST_CHECK(WriteCount == 0 && Dword(NorthConfig[1], 0x90) == 0x43);
    Finish("1022:7454");
    HOST_CHECK(!(NorthConfig[0][0x90] & 1) && !(NorthConfig[1][0x90] & 1));

    *(PULONG)&NorthConfig[1][0x94] = 0;
    HOST_CHECK(!NT_SUCCESS(AgpStartAperture(&Device)) && FramesInUse == 0);
    NorthCount = 0;
    HOST_CHECK(!NT_SUCCESS(AgpStartAperture(&Device)) && FramesInUse == 0);
}

int main(void)
{
    HOST_CHECK(AgpFindChipset(0x8086, 0x1237) == NULL && AgpFindChipset(0x10DE, 0x01A4) == NULL);
    TestIntel();
    TestVia();
    TestSis();
    TestAmd();
    TestAmd64();
    return HOST_CHECK_DONE();
}
