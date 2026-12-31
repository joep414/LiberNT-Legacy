/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a drive whose disk was changed gets the new disk mounted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/iovolume.c"
#include <hostrt.h>

ERESOURCE IopDatabaseResource;

static DEVICE_OBJECT FileSystem;
static struct { DEVICE_OBJECT Device; EXTENDED_DEVOBJ_EXTENSION Extension; } Disk, OldVolumeData, NewVolumeData;
static NTSTATUS VerifyStatus, MountStatus;
static BOOLEAN FileSystemSwaps;
static ULONG Verifies, Mounts;
static PVPB MountedVpb;
static VPB SwappedVpb;

BOOLEAN NTAPI RawFsIsRawFileSystemDeviceObject(PDEVICE_OBJECT DeviceObject) { (void)DeviceObject; return FALSE; }
PDEVICE_OBJECT NTAPI IoGetAttachedDevice(PDEVICE_OBJECT DeviceObject) { return DeviceObject; }

#undef IoCallDriver
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    HOST_CHECK(Stack->MajorFunction == IRP_MJ_FILE_SYSTEM_CONTROL);
    if (Stack->MinorFunction == IRP_MN_VERIFY_VOLUME)
    {
        HOST_CHECK(DeviceObject == &OldVolumeData.Device);
        Verifies++;
        if (FileSystemSwaps)
        {
            /* Some file systems give the drive a new block themselves */
            SwappedVpb.RealDevice = &Disk.Device;
            Disk.Device.Vpb = &SwappedVpb;
        }
        return VerifyStatus;
    }

    HOST_CHECK(Stack->MinorFunction == IRP_MN_MOUNT_VOLUME && DeviceObject == &FileSystem);
    Mounts++;
    MountedVpb = Stack->Parameters.MountVolume.Vpb;
    if (NT_SUCCESS(MountStatus)) MountedVpb->DeviceObject = &NewVolumeData.Device;
    return MountStatus;
}

static PVPB Start(BOOLEAN Mounted, NTSTATUS Verify, NTSTATUS Mount)
{
    PVPB Vpb = ExAllocatePoolZero(NonPagedPool, sizeof(VPB), TAG_VPB);

    RtlZeroMemory(&Disk, sizeof(Disk));
    Disk.Device.DeviceType = FILE_DEVICE_DISK;
    Disk.Device.Flags = DO_VERIFY_VOLUME;
    Disk.Device.DeviceObjectExtension = (PDEVOBJ_EXTENSION)&Disk.Extension;
    OldVolumeData.Device.DeviceObjectExtension = (PDEVOBJ_EXTENSION)&OldVolumeData.Extension;
    NewVolumeData.Device.DeviceObjectExtension = (PDEVOBJ_EXTENSION)&NewVolumeData.Extension;
    OldVolumeData.Device.StackSize = NewVolumeData.Device.StackSize = FileSystem.StackSize = 1;
    KeInitializeEvent(&Disk.Device.DeviceLock, SynchronizationEvent, TRUE);

    Vpb->Type = IO_TYPE_VPB;
    Vpb->Size = sizeof(VPB);
    Vpb->RealDevice = &Disk.Device;
    if (Mounted)
    {
        /* The file system keeps a file open on its volume */
        Vpb->Flags = VPB_MOUNTED | VPB_REMOVE_PENDING;
        Vpb->DeviceObject = &OldVolumeData.Device;
        Vpb->ReferenceCount = 1;
    }
    Disk.Device.Vpb = Disk.Extension.Vpb = Vpb;

    RtlZeroMemory(&SwappedVpb, sizeof(SwappedVpb));
    FileSystemSwaps = FALSE;
    VerifyStatus = Verify;
    MountStatus = Mount;
    Verifies = Mounts = 0;
    MountedVpb = NULL;
    return Vpb;
}

int main(void)
{
    PVPB Old;

    KeInitializeSpinLock(&IopVpbSpinLock);
    ExInitializeResourceLite(&IopDatabaseResource);
    IoInitFileSystemImplementation();
    InsertTailList(&IopDiskFileSystemQueueHead, &FileSystem.Queue.ListEntry);

    /* The same disk is still there: nothing is mounted */
    Old = Start(TRUE, STATUS_SUCCESS, STATUS_SUCCESS);
    HOST_CHECK(IoVerifyVolume(&Disk.Device, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Verifies == 1 && Mounts == 0 && Disk.Device.Vpb == Old && Old->ReferenceCount == 1);

    /* The disk could not be read: the volume stays for the next try */
    Old = Start(TRUE, STATUS_NO_MEDIA_IN_DEVICE, STATUS_SUCCESS);
    HOST_CHECK(IoVerifyVolume(&Disk.Device, FALSE) == STATUS_NO_MEDIA_IN_DEVICE);
    HOST_CHECK(Mounts == 0 && Disk.Device.Vpb == Old && Old->ReferenceCount == 1);

    /* Another disk: it is mounted on a block of its own, and the open files keep the old one */
    Old = Start(TRUE, STATUS_WRONG_VOLUME, STATUS_SUCCESS);
    HOST_CHECK(IoVerifyVolume(&Disk.Device, FALSE) == STATUS_WRONG_VOLUME);
    HOST_CHECK_MSG(Mounts == 1, "%u mounts for the new disk", (unsigned)Mounts);
    HOST_CHECK_MSG(Disk.Device.Vpb != Old && Disk.Extension.Vpb == Disk.Device.Vpb, "the drive still names the old volume");
    if (Disk.Device.Vpb != Old)
    {
        HOST_CHECK(MountedVpb == Disk.Device.Vpb && Disk.Device.Vpb->RealDevice == &Disk.Device);
        HOST_CHECK(Disk.Device.Vpb->Type == IO_TYPE_VPB && Disk.Device.Vpb->Size == sizeof(VPB));
        HOST_CHECK(Disk.Device.Vpb->Flags == (VPB_MOUNTED | VPB_REMOVE_PENDING));
        HOST_CHECK(Disk.Device.Vpb->DeviceObject == &NewVolumeData.Device);
        HOST_CHECK_MSG(Disk.Device.Vpb->ReferenceCount == 0, "%u references are kept on the new volume", (unsigned)Disk.Device.Vpb->ReferenceCount);
    }
    HOST_CHECK(Old->ReferenceCount == 1 && Old->DeviceObject == &OldVolumeData.Device);
    HOST_CHECK(KeReadStateEvent(&Disk.Device.DeviceLock) != 0);

    /* The new disk cannot be mounted: the next open must not find the old volume */
    Old = Start(TRUE, STATUS_WRONG_VOLUME, STATUS_NO_MEDIA_IN_DEVICE);
    HOST_CHECK(IoVerifyVolume(&Disk.Device, FALSE) == STATUS_WRONG_VOLUME);
    HOST_CHECK(Mounts == 1 && Disk.Device.Vpb != Old && !(Disk.Device.Vpb->Flags & VPB_MOUNTED));
    HOST_CHECK(Disk.Device.Vpb->ReferenceCount == 0 && Old->ReferenceCount == 1);

    /* The file system already gave the drive a new block: that one is used */
    Old = Start(TRUE, STATUS_WRONG_VOLUME, STATUS_SUCCESS);
    FileSystemSwaps = TRUE;
    HOST_CHECK(IoVerifyVolume(&Disk.Device, FALSE) == STATUS_WRONG_VOLUME);
    HOST_CHECK(Mounts == 1 && MountedVpb == &SwappedVpb && Disk.Device.Vpb == &SwappedVpb);
    HOST_CHECK(SwappedVpb.ReferenceCount == 0 && Old->ReferenceCount == 1);

    /* Nothing was mounted: the disk is mounted, and no reference is left to block a later lock or dismount */
    Old = Start(FALSE, STATUS_WRONG_VOLUME, STATUS_SUCCESS);
    HOST_CHECK(IoVerifyVolume(&Disk.Device, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Verifies == 0 && Mounts == 1 && Disk.Device.Vpb == Old);
    HOST_CHECK_MSG(Old->ReferenceCount == 0, "%u references are kept", (unsigned)Old->ReferenceCount);
    return HOST_CHECK_DONE();
}
