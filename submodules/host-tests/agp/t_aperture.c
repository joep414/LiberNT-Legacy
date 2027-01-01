/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reserving, backing and mapping parts of an AGP aperture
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

#define APERTURE_BYTES  (4UL * 1024 * 1024)
#define APERTURE_PAGES  (APERTURE_BYTES / PAGE_SIZE)

static AGP_DEVICE Device;
static AGP_BUS_INTERFACE_STANDARD Agp;
static ULONG BaseFrames;

static ULONG Entry(ULONG Page)
{
    return Device.Table[Page];
}

static VOID CheckUnused(ULONG First, ULONG Count, ULONG Line)
{
    ULONG i, Bad = 0;

    for (i = First; i < First + Count; i++)
        Bad += Entry(i) != Device.ScratchEntry;
    HOST_CHECK_MSG(Bad == 0, "line %u: %u of %u entries are not the scratch page", Line, Bad, Count);
}

static VOID Start(VOID)
{
    ResetMachine(&Device, 0x8086, 0x7190, APERTURE_BYTES);
    *(PULONG)&TargetConfig[0xB0] = 0xA000;
    TableLocator = IntelTable;
    HOST_CHECK(AgpStartAperture(&Device) == STATUS_SUCCESS);
    BaseFrames = FramesInUse;
    RtlZeroMemory(&Agp, sizeof(Agp));
    HOST_CHECK(AgpQueryInterface(&Device, &Agp, sizeof(Agp), AGP_BUS_INTERFACE_V4) == STATUS_SUCCESS);
}

static VOID Stop(VOID)
{
    AgpStopAperture(&Device);
    HOST_CHECK_MSG(FramesInUse == 0, "%u frames leaked", FramesInUse);
    HOST_CHECK(Mappings == 0);
    HOST_CHECK(!(TargetConfig[0x51] & 2));
}

static VOID TestStart(VOID)
{
    PHYSICAL_ADDRESS Base;
    PVOID Range;

    Start();
    HOST_CHECK(Device.Ready && Device.ApertureBase.QuadPart == APERTURE_BASE && Device.AperturePages == APERTURE_PAGES);
    HOST_CHECK(*(PULONG)&TargetConfig[0x10] == (APERTURE_BASE | 8));
    HOST_CHECK(*(PULONG)&TargetConfig[0xB0] == 0xA080 && (TargetConfig[0x51] & 2));
    HOST_CHECK(*(PULONG)&TargetConfig[0xB8] == Device.TablePhysical.LowPart);
    CheckUnused(0, APERTURE_PAGES, __LINE__);
    HOST_CHECK(Device.ScratchEntry == (MmGetPhysicalAddress(Device.Scratch).LowPart | 0x17));
    HOST_CHECK(Agp.AgpSize == APERTURE_BYTES && Agp.AgpBase.QuadPart == APERTURE_BASE);
    HOST_CHECK(Agp.Capabilities == AGP_CAPABILITIES_MAP_PHYSICAL && Agp.MaxPhysicalAddress.QuadPart == MAXULONG);
    HOST_CHECK(Agp.ReserveMemory(Agp.AgpContext, APERTURE_PAGES, MmWriteCombined, &Range, &Base) == STATUS_SUCCESS);
    HOST_CHECK(Agp.ReleaseMemory(Agp.AgpContext, Range) == STATUS_SUCCESS);
    Stop();

    ResetMachine(&Device, 0x8086, 0x7190, APERTURE_BYTES);
    TableLocator = IntelTable;
    FlushBroken = TRUE;
    HOST_CHECK(AgpStartAperture(&Device) != STATUS_SUCCESS && !Device.Ready);
    HOST_CHECK(FramesInUse == 0 && Mappings == 0 && !(TargetConfig[0x51] & 2));
    HOST_CHECK(AgpQueryInterface(&Device, &Agp, sizeof(Agp), 1) == STATUS_NOT_SUPPORTED);

    ResetMachine(&Device, 0x8086, 0x7190, APERTURE_BYTES);
    ContiguousFails = TRUE;
    HOST_CHECK(AgpStartAperture(&Device) == STATUS_INSUFFICIENT_RESOURCES && FramesInUse == 0);

    ResetMachine(&Device, 0x8086, 0x7190, APERTURE_BYTES);
    *(PULONG)&TargetConfig[0x10] = 8;
    HOST_CHECK(!NT_SUCCESS(AgpStartAperture(&Device)) && FramesInUse == 0);
}

static VOID TestCommit(VOID)
{
    PHYSICAL_ADDRESS First, Second, Address;
    PVOID A, B, C;
    PMDL Mdl;
    ULONG i;

    Start();
    HOST_CHECK(Agp.ReserveMemory(Agp.AgpContext, 40, MmWriteCombined, &A, &First) == STATUS_SUCCESS);
    HOST_CHECK(Agp.ReserveMemory(Agp.AgpContext, 1, MmNonCached, &B, &Second) == STATUS_SUCCESS);
    HOST_CHECK(First.QuadPart == APERTURE_BASE && Second.QuadPart == APERTURE_BASE + 0x30000);
    HOST_CHECK(Agp.ReserveMemory(Agp.AgpContext, 1, MmCached, &C, &Address) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(Agp.ReserveMemory(Agp.AgpContext, 0, MmNonCached, &C, &Address) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Agp.ReserveMemory(Agp.AgpContext, APERTURE_PAGES, MmNonCached, &C, &Address) == STATUS_INSUFFICIENT_RESOURCES);

    HOST_CHECK(Agp.CommitMemory(Agp.AgpContext, A, 4, 4, NULL, &Address) == STATUS_SUCCESS);
    HOST_CHECK(Address.QuadPart == APERTURE_BASE + 4 * PAGE_SIZE && FramesInUse == BaseFrames + 4);
    CheckUnused(0, 4, __LINE__);
    CheckUnused(8, 40, __LINE__);
    for (i = 4; i < 8; i++)
        HOST_CHECK((Entry(i) & 0xFFF) == 0x17 && FrameState[(Entry(i) >> 12) - FIRST_FRAME] == 2);

    HOST_CHECK(Agp.CommitMemory(Agp.AgpContext, A, 40, 0, NULL, &Address) == STATUS_SUCCESS);
    HOST_CHECK(Address.QuadPart == APERTURE_BASE && FramesInUse == BaseFrames + 40 && ChunkRequests != 0);
    HOST_CHECK(Agp.CommitMemory(Agp.AgpContext, A, 40, 1, NULL, &Address) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Agp.CommitMemory(Agp.AgpContext, A, 1, MAXULONG, NULL, &Address) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Agp.CommitMemory(Agp.AgpContext, &Device, 1, 0, NULL, &Address) == STATUS_INVALID_PARAMETER);

    Mdl = ExAllocatePoolWithTag(NonPagedPool, sizeof(MDL) + 8 * sizeof(PFN_NUMBER), 'tseT');
    RtlZeroMemory(Mdl, sizeof(MDL));
    Mdl->ByteCount = 8 * PAGE_SIZE;
    HOST_CHECK(Agp.GetMappedPages(Agp.AgpContext, A, 8, 2, Mdl) == STATUS_SUCCESS);
    for (i = 0; i < 8; i++)
        HOST_CHECK(MmGetMdlPfnArray(Mdl)[i] == Entry(2 + i) >> 12);
    HOST_CHECK(Agp.GetMappedPages(Agp.AgpContext, B, 1, 0, Mdl) != STATUS_SUCCESS);

    HOST_CHECK(Agp.FreeMemory(Agp.AgpContext, A, 3, 2) == STATUS_SUCCESS);
    HOST_CHECK(FramesInUse == BaseFrames + 37);
    CheckUnused(2, 3, __LINE__);
    HOST_CHECK(Entry(1) != Device.ScratchEntry && Entry(5) != Device.ScratchEntry);
    HOST_CHECK(Agp.GetMappedPages(Agp.AgpContext, A, 8, 2, Mdl) != STATUS_SUCCESS);
    HOST_CHECK(Agp.FreeMemory(Agp.AgpContext, A, 40, 0) == STATUS_SUCCESS && FramesInUse == BaseFrames);

    AllocationBudget = 20;
    ChunksFail = TRUE;
    HOST_CHECK(Agp.CommitMemory(Agp.AgpContext, A, 12, 0, NULL, &Address) == STATUS_SUCCESS);
    HOST_CHECK(Agp.CommitMemory(Agp.AgpContext, A, 40, 0, NULL, &Address) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(FramesInUse == BaseFrames + 12);
    CheckUnused(12, 36, __LINE__);
    HOST_CHECK(Entry(11) != Device.ScratchEntry);
    AllocationBudget = MAXULONG;

    HOST_CHECK(Agp.ReleaseMemory(Agp.AgpContext, A) == STATUS_SUCCESS && FramesInUse == BaseFrames);
    HOST_CHECK(Agp.ReleaseMemory(Agp.AgpContext, A) == STATUS_INVALID_PARAMETER);
    CheckUnused(0, APERTURE_PAGES, __LINE__);
    HOST_CHECK(Agp.ReserveMemory(Agp.AgpContext, 40, MmWriteCombined, &A, &Address) == STATUS_SUCCESS && Address.QuadPart == APERTURE_BASE);
    HOST_CHECK(Agp.CommitMemory(Agp.AgpContext, A, 40, 0, NULL, &Address) == STATUS_SUCCESS);
    ExFreePoolWithTag(Mdl, 'tseT');
    Stop();
}

static VOID TestMap(VOID)
{
    PHYSICAL_ADDRESS Address;
    PVOID Range;
    PMDL Mdl;
    ULONG i;

    Start();
    Mdl = ExAllocatePoolWithTag(NonPagedPool, sizeof(MDL) + 4 * sizeof(PFN_NUMBER), 'tseT');
    RtlZeroMemory(Mdl, sizeof(MDL));
    Mdl->ByteCount = 4 * PAGE_SIZE;
    Mdl->MdlFlags = MDL_PAGES_LOCKED;
    for (i = 0; i < 4; i++)
        MmGetMdlPfnArray(Mdl)[i] = FIRST_FRAME + 4000 - i;
    HOST_CHECK(Agp.ReserveMemory(Agp.AgpContext, 16, MmWriteCombined, &Range, &Address) == STATUS_SUCCESS);
    CacheFlushes = TargetFlushes = 0;
    HOST_CHECK(Agp.MapMemory(Agp.AgpContext, Range, 4, 3, Mdl, &Address) == STATUS_SUCCESS);
    HOST_CHECK(Address.QuadPart == APERTURE_BASE + 3 * PAGE_SIZE && CacheFlushes == 1 && TargetFlushes != 0);
    for (i = 0; i < 4; i++)
        HOST_CHECK(Entry(3 + i) == ((FIRST_FRAME + 4000 - i) << 12 | 0x17));
    HOST_CHECK(Agp.MapMemory(Agp.AgpContext, Range, 4, 6, Mdl, &Address) != STATUS_SUCCESS);
    HOST_CHECK(Agp.MapMemory(Agp.AgpContext, Range, 5, 8, Mdl, &Address) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Agp.FreeMemory(Agp.AgpContext, Range, 4, 3) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Agp.UnMapMemory(Agp.AgpContext, Range, 4, 3, Mdl) == STATUS_SUCCESS);
    CheckUnused(0, APERTURE_PAGES, __LINE__);
    HOST_CHECK(Agp.CommitMemory(Agp.AgpContext, Range, 1, 0, NULL, &Address) == STATUS_SUCCESS);
    HOST_CHECK(Agp.UnMapMemory(Agp.AgpContext, Range, 1, 0, Mdl) == STATUS_INVALID_PARAMETER);
    if (sizeof(PFN_NUMBER) > sizeof(ULONG))
    {
        MmGetMdlPfnArray(Mdl)[3] = (PFN_NUMBER)0x100000;
        HOST_CHECK(Agp.MapMemory(Agp.AgpContext, Range, 4, 8, Mdl, &Address) == STATUS_INVALID_PARAMETER);
        CheckUnused(8, 4, __LINE__);
    }
    HOST_CHECK(Agp.CheckIntegrity(Agp.AgpContext) == STATUS_SUCCESS);
    ((PULONG)Device.Table)[500] = 0x17;
    HOST_CHECK(Agp.CheckIntegrity(Agp.AgpContext) != STATUS_SUCCESS);
    ExFreePoolWithTag(Mdl, 'tseT');
    Stop();
}

static VOID TestInterface(VOID)
{
    static const USHORT Sizes[] = { 0, AGP_BUS_INTERFACE_V1_SIZE, AGP_BUS_INTERFACE_V2_SIZE, AGP_BUS_INTERFACE_V3_SIZE, AGP_BUS_INTERFACE_V4_SIZE };
    USHORT Version;

    Start();
    HOST_CHECK(Device.References == 1);
    for (Version = 1; Version <= 4; Version++)
    {
        RtlFillMemory(&Agp, sizeof(Agp), 0xCC);
        HOST_CHECK(AgpQueryInterface(&Device, &Agp, Sizes[Version] - 1, Version) == STATUS_BUFFER_TOO_SMALL);
        HOST_CHECK(Agp.Size == 0xCCCC);
        HOST_CHECK(AgpQueryInterface(&Device, &Agp, Sizes[Version], Version) == STATUS_SUCCESS);
        HOST_CHECK(Agp.Size == Sizes[Version] && Agp.Version == Version);
        HOST_CHECK_MSG(((PUCHAR)&Agp)[Sizes[Version]] == 0xCC, "version %u writes past its size", Version);
        Agp.InterfaceDereference(Agp.AgpContext);
    }
    HOST_CHECK(Device.References == 1);
    HOST_CHECK(AgpQueryInterface(&Device, &Agp, sizeof(Agp), 0) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(AgpQueryInterface(&Device, &Agp, sizeof(Agp), 5) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(AgpQueryInterface(&Device, &Agp, sizeof(Agp), 4) == STATUS_SUCCESS);
    HOST_CHECK(Agp.SetRate(Agp.AgpContext, 1) == STATUS_SUCCESS && (Device.Command & 7) == 1);
    HOST_CHECK(Agp.SetRate(Agp.AgpContext, 4) == STATUS_NOT_SUPPORTED && (Device.Command & 7) == 1);
    HOST_CHECK((*(PULONG)&TargetConfig[0xA8] & 0x107) == 0x101);

    RtlZeroMemory(TargetConfig + 0x50, 0xB0 - 0x50);
    *(PULONG)&TargetConfig[0xB0] = 0;
    *(PULONG)&TargetConfig[0xB8] = 0;
    *(PULONG)&MasterConfig[0x4C] = 0;
    AgpRestoreHardware(&Device);
    HOST_CHECK((TargetConfig[0x51] & 2) && (TargetConfig[0xB0] & 0x80));
    HOST_CHECK(*(PULONG)&TargetConfig[0xB8] == Device.TablePhysical.LowPart);
    HOST_CHECK(*(PULONG)&TargetConfig[0xA8] == Device.Command && *(PULONG)&MasterConfig[0x4C] == Device.Command);
    Stop();
}

int main(void)
{
    TestStart();
    TestCommit();
    TestMap();
    TestInterface();
    return HOST_CHECK_DONE();
}
