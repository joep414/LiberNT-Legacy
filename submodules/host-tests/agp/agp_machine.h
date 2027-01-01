/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A machine whose aperture is translated by a table that the chipset rereads only after a flush
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <initguid.h>
#include "agp.h"
#include <hostrt.h>

#define FRAME_COUNT     8192
#define FIRST_FRAME     0x1000
#define APERTURE_BASE   0xE0000000UL
#define MMIO_BASE       0xD0000000UL

typedef struct _CONFIG_WRITE
{
    ULONG Offset, Length, Value;
} CONFIG_WRITE;

static __attribute__((aligned(4096))) UCHAR Memory[FRAME_COUNT][PAGE_SIZE];
static UCHAR FrameState[FRAME_COUNT];
static __attribute__((aligned(4096))) UCHAR Window[16 * PAGE_SIZE];
static __attribute__((aligned(4096))) UCHAR Mmio[PAGE_SIZE];
static ULONG CachedTable[65536];
static ULONG CachedEntries;
static UCHAR TargetConfig[256], BridgeConfig[256], MasterConfig[256], NorthConfig[8][256];
static ULONG NorthCount;
static ULONG BarMask;
static CONFIG_WRITE Writes[256];
static ULONG WriteCount;
static ULONG FramesInUse, ChunkRequests, SingleRequests, AllocationBudget = MAXULONG;
static ULONG CacheFlushes, Mappings, TargetFlushes;
static BOOLEAN ContiguousFails, ChunksFail, FlushBroken;
static const AGP_BACKEND *ActiveBackend;
static PHYSICAL_ADDRESS (*TableLocator)(VOID);

#define KEEP_CACHED_TABLE   (-1LL)

static PUCHAR FrameData(ULONG64 Physical)
{
    ULONG64 Frame = Physical >> PAGE_SHIFT;

    return (Frame >= FIRST_FRAME && Frame < FIRST_FRAME + FRAME_COUNT) ? Memory[Frame - FIRST_FRAME] : NULL;
}

static VOID RefreshWindow(VOID)
{
    PHYSICAL_ADDRESS Located;
    ULONG i;

    if (FlushBroken || TableLocator == NULL)
        return;
    Located = TableLocator();
    if (Located.QuadPart == KEEP_CACHED_TABLE)
        return;
    TargetFlushes++;
    for (i = 0; i < RTL_NUMBER_OF(Window) / PAGE_SIZE; i++)
    {
        PULONG Table = (PULONG)FrameData(Located.QuadPart);
        PUCHAR Page = Table ? FrameData(Table[i] & ~(PAGE_SIZE - 1)) : NULL;

        if (Page != NULL)
            RtlCopyMemory(Window + i * PAGE_SIZE, Page, PAGE_SIZE);
        else
            RtlFillMemory(Window + i * PAGE_SIZE, PAGE_SIZE, 0xFF);
    }
}

static PVOID AllocateFrames(ULONG Count, ULONG64 Highest)
{
    ULONG First, i;

    for (First = 0; First + Count <= FRAME_COUNT; First++)
    {
        for (i = 0; i < Count && !FrameState[First + i]; i++)
            ;
        if (i == Count)
        {
            HOST_CHECK((((ULONG64)FIRST_FRAME + First + Count) << PAGE_SHIFT) - 1 <= Highest);
            RtlFillMemory(&FrameState[First], Count, 1);
            FramesInUse += Count;
            return Memory[First];
        }
        First += i;
    }
    return NULL;
}

PVOID NTAPI MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Multiple, MEMORY_CACHING_TYPE Type)
{
    (void)Low; (void)Multiple;
    HOST_CHECK(Type == MmNonCached);
    return ContiguousFails ? NULL : AllocateFrames((ULONG)((Bytes + PAGE_SIZE - 1) >> PAGE_SHIFT), High.QuadPart);
}

VOID NTAPI MmFreeContiguousMemorySpecifyCache(PVOID Address, SIZE_T Bytes, MEMORY_CACHING_TYPE Type)
{
    ULONG First = (ULONG)(((PUCHAR)Address - Memory[0]) >> PAGE_SHIFT), Count = (ULONG)((Bytes + PAGE_SIZE - 1) >> PAGE_SHIFT), i;

    HOST_CHECK(Type == MmNonCached);
    for (i = 0; i < Count; i++)
    {
        HOST_CHECK(FrameState[First + i] == 1);
        FrameState[First + i] = 0;
    }
    FramesInUse -= Count;
}

PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = ((ULONG64)FIRST_FRAME << PAGE_SHIFT) + ((PUCHAR)Address - Memory[0]);
    return Physical;
}

PMDL NTAPI MmAllocatePagesForMdlEx(PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Skip, SIZE_T Bytes, MEMORY_CACHING_TYPE Type, ULONG Flags)
{
    ULONG Count = (ULONG)(Bytes >> PAGE_SHIFT), i;
    PVOID Address;
    PMDL Mdl;

    (void)Low; (void)Skip;
    HOST_CHECK(Type == MmWriteCombined || Type == MmNonCached);
    HOST_CHECK(Flags & MM_ALLOCATE_FULLY_REQUIRED);
    HOST_CHECK(High.QuadPart <= MAXULONG);
    if (Flags & MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS)
    {
        ChunkRequests++;
        if (ChunksFail)
            return NULL;
    }
    else
    {
        SingleRequests++;
    }
    if (Count > AllocationBudget)
        return NULL;
    Address = AllocateFrames(Count, High.QuadPart);
    if (Address == NULL)
        return NULL;
    AllocationBudget -= Count;
    Mdl = ExAllocatePoolWithTag(NonPagedPool, sizeof(MDL) + Count * sizeof(PFN_NUMBER), 'tseT');
    RtlZeroMemory(Mdl, sizeof(MDL));
    Mdl->ByteCount = Count << PAGE_SHIFT;
    Mdl->MdlFlags = MDL_PAGES_LOCKED;
    for (i = 0; i < Count; i++)
    {
        MmGetMdlPfnArray(Mdl)[i] = (PFN_NUMBER)(MmGetPhysicalAddress(Address).QuadPart >> PAGE_SHIFT) + i;
        FrameState[((PUCHAR)Address - Memory[0]) / PAGE_SIZE + i] = 2;
    }
    return Mdl;
}

VOID NTAPI MmFreePagesFromMdl(PMDL Mdl)
{
    ULONG Count = Mdl->ByteCount >> PAGE_SHIFT, i;

    HOST_CHECK(Mdl->MdlFlags & MDL_PAGES_LOCKED);
    for (i = 0; i < Count; i++)
    {
        ULONG Frame = (ULONG)MmGetMdlPfnArray(Mdl)[i] - FIRST_FRAME;

        HOST_CHECK(Frame < FRAME_COUNT && FrameState[Frame] == 2);
        FrameState[Frame] = 0;
    }
    FramesInUse -= Count;
    AllocationBudget = AllocationBudget == MAXULONG ? MAXULONG : AllocationBudget + Count;
}

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Physical, SIZE_T Bytes, MEMORY_CACHING_TYPE Type)
{
    HOST_CHECK(Type == MmNonCached);
    Mappings++;
    if (Physical.QuadPart == MMIO_BASE)
        return Mmio;
    HOST_CHECK(Physical.QuadPart == APERTURE_BASE && Bytes <= sizeof(Window));
    return Window;
}

VOID NTAPI MmUnmapIoSpace(PVOID Address, SIZE_T Bytes)
{
    (void)Address; (void)Bytes;
    Mappings--;
}

BOOLEAN NTAPI KeInvalidateAllCaches(VOID)
{
    CacheFlushes++;
    return TRUE;
}

VOID NTAPI KeStallExecutionProcessor(ULONG Microseconds)
{
    (void)Microseconds;
    *(PULONG)&Mmio[0x0C] = 0;
    RefreshWindow();
}

static ULONG NTAPI GetTarget(PVOID Context, ULONG Type, PVOID Buffer, ULONG Offset, ULONG Length)
{
    (void)Type;
    HOST_CHECK(Context == TargetConfig);
    RtlCopyMemory(Buffer, TargetConfig + Offset, Length);
    return Length;
}

static ULONG NTAPI SetTarget(PVOID Context, ULONG Type, PVOID Buffer, ULONG Offset, ULONG Length)
{
    ULONG Value = 0;

    (void)Type;
    HOST_CHECK(Context == TargetConfig);
    RtlCopyMemory(&Value, Buffer, Length);
    if (WriteCount < RTL_NUMBER_OF(Writes))
    {
        Writes[WriteCount].Offset = Offset;
        Writes[WriteCount].Length = Length;
        Writes[WriteCount++].Value = Value;
    }
    if (Offset == 0x10)
        Value = (Value & BarMask) | (*(PULONG)&TargetConfig[0x10] & 0xF);
    RtlCopyMemory(TargetConfig + Offset, &Value, Length);
    RefreshWindow();
    return Length;
}

static ULONG NTAPI GetBridge(PVOID Context, ULONG Type, PVOID Buffer, ULONG Offset, ULONG Length)
{
    (void)Context; (void)Type;
    RtlCopyMemory(Buffer, BridgeConfig + Offset, Length);
    return Length;
}

static PUCHAR FindConfig(ULONG Bus, ULONG Slot)
{
    PCI_SLOT_NUMBER Number;

    Number.u.AsULONG = Slot;
    if (Bus == 1 && Slot == 0)
        return MasterConfig;
    if (Bus == 0 && Number.u.bits.FunctionNumber == 3 && Number.u.bits.DeviceNumber >= 24 &&
        Number.u.bits.DeviceNumber < 24 + NorthCount)
    {
        return NorthConfig[Number.u.bits.DeviceNumber - 24];
    }
    return NULL;
}

ULONG NTAPI HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    PUCHAR Config = FindConfig(Bus, Slot);

    HOST_CHECK(Type == PCIConfiguration);
    if (Config == NULL)
        RtlFillMemory(Buffer, Length, 0xFF);
    else
        RtlCopyMemory(Buffer, Config + Offset, Length);
    return Length;
}

ULONG NTAPI HalSetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    PUCHAR Config = FindConfig(Bus, Slot);

    HOST_CHECK(Type == PCIConfiguration && Config != NULL);
    if (Config != NULL)
        RtlCopyMemory(Config + Offset, Buffer, Length);
    RefreshWindow();
    return Length;
}

static VOID SetCapability(PUCHAR Config, UCHAR Offset, UCHAR Major, UCHAR Minor, ULONG Status)
{
    ((PPCI_COMMON_CONFIG)Config)->Status |= PCI_STATUS_CAPABILITIES_LIST;
    Config[0x34] = Offset;
    Config[Offset] = PCI_CAPABILITY_ID_AGP;
    Config[Offset + 1] = 0;
    Config[Offset + 2] = (UCHAR)(Major << 4 | Minor);
    *(PULONG)&Config[Offset + 4] = Status;
}

static VOID ResetMachine(PAGP_DEVICE Device, USHORT Vendor, USHORT Id, ULONG ApertureBytes)
{
    RtlZeroMemory(TargetConfig, sizeof(TargetConfig));
    RtlZeroMemory(BridgeConfig, sizeof(BridgeConfig));
    RtlZeroMemory(MasterConfig, sizeof(MasterConfig));
    RtlZeroMemory(NorthConfig, sizeof(NorthConfig));
    RtlZeroMemory(FrameState, sizeof(FrameState));
    RtlZeroMemory(Mmio, sizeof(Mmio));
    RtlZeroMemory(Device, sizeof(*Device));
    FramesInUse = ChunkRequests = SingleRequests = CacheFlushes = Mappings = WriteCount = TargetFlushes = NorthCount = 0;
    AllocationBudget = MAXULONG;
    ContiguousFails = ChunksFail = FlushBroken = FALSE;
    TableLocator = NULL;
    BarMask = ~(ApertureBytes - 1);
    *(PULONG)&TargetConfig[0x10] = APERTURE_BASE | 8;
    ((PPCI_COMMON_CONFIG)TargetConfig)->VendorID = Vendor;
    ((PPCI_COMMON_CONFIG)TargetConfig)->DeviceID = Id;
    ((PPCI_COMMON_CONFIG)MasterConfig)->VendorID = 0x12D2;
    ((PPCI_COMMON_CONFIG)MasterConfig)->DeviceID = 0x0019;
    BridgeConfig[0x19] = 1;
    SetCapability(TargetConfig, 0xA0, 1, 0, 0x1F000203);
    SetCapability(MasterConfig, 0x44, 1, 0, 0x04000003);
    Device->Target.Context = TargetConfig;
    Device->Target.GetBusData = GetTarget;
    Device->Target.SetBusData = SetTarget;
    Device->Target.CapabilityID = PCI_CAPABILITY_ID_AGP;
    Device->Bridge.GetBusData = GetBridge;
    Device->Capability = 0xA0;
    Device->Major = 1;
    Device->Chipset = AgpFindChipset(Vendor, Id);
    if (Device->Chipset != NULL)
        Device->Backend = Device->Chipset->Backend;
    ExInitializeFastMutex(&Device->Lock);
    KeInitializeSpinLock(&Device->HardwareLock);
    InitializeListHead(&Device->Ranges);
}

static PHYSICAL_ADDRESS IntelTable(VOID)
{
    PHYSICAL_ADDRESS Table;

    Table.QuadPart = (TargetConfig[0x51] & 2) && (TargetConfig[0xB0] & 0x80) ? *(PULONG)&TargetConfig[0xB8] : 0;
    return Table;
}
