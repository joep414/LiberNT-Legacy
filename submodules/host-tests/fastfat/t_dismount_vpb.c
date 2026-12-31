/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A dismounted volume frees its VPB, whoever gave the drive a new one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/fastfat/fatprocs.h"

static VOID FatTestFree(PVOID Pool);
#undef ExFreePool
#define ExFreePool FatTestFree
#include "drivers/filesystems/fastfat/strucsup.c"
#include <hostrt.h>

FAT_DATA FatData;
LARGE_INTEGER FatLargeZero;

static PVPB Watched;
static ULONG Freed;

/* Only what the driver frees is counted */
static VOID FatTestFree(PVOID Pool)
{
    if (Pool == Watched) Freed++;
}

VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql) { *Irql = PASSIVE_LEVEL; }
VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql) { }
VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT DeviceObject) { }
VOID FatFspClose(PVCB Vcb) { }
VOID FatCloseEaFile(PIRP_CONTEXT IrpContext, PVCB Vcb, BOOLEAN FlushFirst) { }
VOID NTAPI FsRtlNotifyUninitializeSync(PNOTIFY_SYNC *NotifySync) { }
VOID NTAPI FsRtlUninitializeLargeMcb(PLARGE_MCB Mcb) { }
VOID NTAPI FsRtlTeardownPerStreamContexts(PFSRTL_ADVANCED_FCB_HEADER Header) { }
VOID NTAPI FsRtlDeleteTunnelCache(PTUNNEL Cache) { }

static void Check(BOOLEAN SwappedByKernel, ULONG References, ULONG WantFreed, int Line)
{
    static VOLUME_DEVICE_OBJECT Volume;
    static DEVICE_OBJECT Disk, Target;
    static VPB Old, New;
    static IRP_CONTEXT Context;
    PVCB Vcb = &Volume.Vcb;
    BOOLEAN Deleted;

    RtlZeroMemory(&Volume, sizeof(Volume));
    RtlZeroMemory(&Old, sizeof(Old));
    RtlZeroMemory(&New, sizeof(New));
    RtlZeroMemory(&Context, sizeof(Context));
    InitializeListHead(&FatData.VcbQueue);
    InsertTailList(&FatData.VcbQueue, &Vcb->VcbLinks);
    ExInitializeResourceLite(&Vcb->Resource);
    ExInitializeResourceLite(&Vcb->ChangeBitMapResource);
    InitializeListHead(&Vcb->AsyncCloseList);
    InitializeListHead(&Vcb->DelayedCloseList);
    Vcb->TargetDeviceObject = &Target;
    Vcb->SwapVpb = ExAllocatePoolZero(NonPagedPool, sizeof(VPB), TAG_VPB);
    Vcb->VcbCondition = VcbNotMounted;
    Vcb->Vpb = &Old;
    Old.RealDevice = &Disk;
    Old.ReferenceCount = References;
    Disk.Vpb = SwappedByKernel ? &New : &Old;
    Watched = &Old;
    Freed = 0;

    Deleted = FatCheckForDismount(&Context, Vcb, FALSE);
    HOST_CHECK_MSG(Deleted == (WantFreed != 0), "line %d: deleted %u", Line, Deleted);
    HOST_CHECK_MSG(Freed == WantFreed, "line %d: the VPB was freed %u times", Line, (unsigned)Freed);
    HOST_CHECK_MSG(Disk.Vpb != &Old || References != 0, "line %d: the drive names a freed VPB", Line);
    if (SwappedByKernel) HOST_CHECK(Disk.Vpb == &New);
}

int main(void)
{
    /* The driver gives the drive its spare VPB */
    Check(FALSE, 0, 1, __LINE__);
    /* The kernel already mounted another disk on a VPB of its own */
    Check(TRUE, 0, 1, __LINE__);
    /* A file is still open: the volume stays */
    Check(TRUE, 1, 0, __LINE__);
    Check(FALSE, 1, 0, __LINE__);
    return HOST_CHECK_DONE();
}
