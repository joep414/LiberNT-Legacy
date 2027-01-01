/*
 * PROJECT:     LiberNT AGP bus filter driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Common definitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntifs.h>
#include <wdmguid.h>
#include <ntagp.h>

#define TAG_AGP 'pgAL'

#define AGP_ENTRIES_PER_PAGE    (PAGE_SIZE / sizeof(ULONG))
#define AGP_GRANULE_SHIFT       (16 - PAGE_SHIFT)
#define AGP_GRANULE_PAGES       (1UL << AGP_GRANULE_SHIFT)

#define AGP_MAX_CAPABILITIES    48

typedef struct _AGP_DEVICE AGP_DEVICE, *PAGP_DEVICE;

typedef struct _AGP_BACKEND
{
    NTSTATUS (*QueryAperture)(_Inout_ PAGP_DEVICE Device);
    NTSTATUS (*Enable)(_In_ PAGP_DEVICE Device);
    VOID (*Disable)(_In_ PAGP_DEVICE Device);
    NTSTATUS (*FlushTlb)(_In_ PAGP_DEVICE Device);
    ULONG EntryFlags;
    BOOLEAN TwoLevel;
} AGP_BACKEND, *PAGP_BACKEND;

typedef struct _AGP_CHIPSET
{
    USHORT VendorId;
    USHORT DeviceId;
    const AGP_BACKEND *Backend;
    UCHAR ErrorOffset;
    UCHAR ErrorClear;
    ULONG MaximumTableAddress;
} AGP_CHIPSET, *PAGP_CHIPSET;

typedef struct _AGP_RANGE
{
    LIST_ENTRY Entry;
    ULONG FirstPage;
    ULONG PageCount;
    MEMORY_CACHING_TYPE CacheType;
    ULONG Frames[ANYSIZE_ARRAY];
} AGP_RANGE, *PAGP_RANGE;

#define AGP_FRAME_OWNED         0x80000000UL
#define AGP_FRAME_NEW           0x40000000UL
#define AGP_FRAME_MASK          0x000FFFFFUL

struct _AGP_DEVICE
{
    PDEVICE_OBJECT Self;
    PDEVICE_OBJECT Lower;
    IO_REMOVE_LOCK RemoveLock;
    AGP_TARGET_BUS_INTERFACE_STANDARD Target;
    BUS_INTERFACE_STANDARD Bridge;
    const AGP_CHIPSET *Chipset;
    const AGP_BACKEND *Backend;
    UCHAR Capability;
    ULONG Major;
    ULONG Minor;

    PHYSICAL_ADDRESS ApertureBase;
    ULONG AperturePages;
    volatile ULONG *Table;
    PHYSICAL_ADDRESS TablePhysical;
    volatile ULONG *Directory;
    PHYSICAL_ADDRESS DirectoryPhysical;
    PUCHAR Registers;
    PVOID Scratch;
    ULONG ScratchEntry;
    ULONG NorthBridges;

    FAST_MUTEX Lock;
    KSPIN_LOCK HardwareLock;
    LIST_ENTRY Ranges;
    RTL_BITMAP Granules;
    PULONG GranuleBuffer;

    ULONG Command;
    ULONG MasterBus;
    ULONG MasterSlot;
    UCHAR MasterCapability;
    LONG References;
    BOOLEAN Enabled;
    BOOLEAN Ready;
};

extern const AGP_BACKEND AgpIntelBackend;
extern const AGP_BACKEND AgpViaBackend;
extern const AGP_BACKEND AgpSisBackend;
extern const AGP_BACKEND AgpAmdBackend;
extern const AGP_BACKEND AgpAmd64Backend;
extern const AGP_BACKEND AgpGeneric3Backend;

const AGP_CHIPSET *
AgpFindChipset(
    _In_ USHORT VendorId,
    _In_ USHORT DeviceId);

ULONG
AgpReadTarget(
    _In_ PAGP_DEVICE Device,
    _In_ ULONG Offset,
    _In_ ULONG Length);

VOID
AgpWriteTarget(
    _In_ PAGP_DEVICE Device,
    _In_ ULONG Offset,
    _In_ ULONG Length,
    _In_ ULONG Value);

UCHAR
AgpFindMasterCapability(
    _In_ ULONG Bus,
    _In_ ULONG Slot);

ULONG
AgpReadConfig(
    _In_ ULONG Bus,
    _In_ ULONG Slot,
    _In_ ULONG Offset);

VOID
AgpWriteConfig(
    _In_ ULONG Bus,
    _In_ ULONG Slot,
    _In_ ULONG Offset,
    _In_ ULONG Value);

BOOLEAN
AgpSelectCommand(
    _In_ ULONG TargetStatus,
    _In_ ULONG MasterStatus,
    _In_ ULONG RateFlags,
    _Out_ PULONG Command);

NTSTATUS
AgpProgramRate(
    _Inout_ PAGP_DEVICE Device,
    _In_ ULONG RateFlags);

NTSTATUS
AgpStartAperture(
    _Inout_ PAGP_DEVICE Device);

VOID
AgpStopAperture(
    _Inout_ PAGP_DEVICE Device);

VOID
AgpRestoreHardware(
    _In_ PAGP_DEVICE Device);

VOID
AgpWriteCommand(
    _In_ PAGP_DEVICE Device,
    _In_ ULONG Command);

NTSTATUS
AgpWaitForClear(
    _In_ ULONG (*Read)(_In_ PAGP_DEVICE Device, _In_ ULONG Index),
    _In_ PAGP_DEVICE Device,
    _In_ ULONG Index);

NTSTATUS
AgpQueryInterface(
    _Inout_ PAGP_DEVICE Device,
    _Inout_ PAGP_BUS_INTERFACE_STANDARD Interface,
    _In_ USHORT Size,
    _In_ USHORT Version);
