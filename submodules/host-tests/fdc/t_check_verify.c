/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A floppy drive answers every form of the disk change check, so a volume can be verified after a swap
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <wchar.h>
#include <stdio.h>
#define _swprintf FdcSwprintf
#include "drivers/storage/floppy/floppy/floppy.c"
#include "drivers/storage/floppy/floppy/ioctl.c"
#include <hostrt.h>

static BOOLEAN bChangeLine, bMedia;
static ULONG cCompleted;

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost) { cCompleted++; }
VOID NTAPI IoSetHardErrorOrVerifyDevice(PIRP Irp, PDEVICE_OBJECT DeviceObject) { }
BOOLEAN NTAPI KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc) { return FALSE; }
BOOLEAN NTAPI KeCancelTimer(PKTIMER Timer) { return FALSE; }
VOID NTAPI KeClearEvent(PRKEVENT Event) { }
LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait) { return 0; }
NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval) { return STATUS_SUCCESS; }
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwTurnOnMotor(PDRIVE_INFO p) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwTurnOffMotor(PCONTROLLER_INFO p) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwSetDataRate(PCONTROLLER_INFO p, UCHAR DataRate) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwSpecify(PCONTROLLER_INFO p, UCHAR HeadLoadTime, UCHAR HeadUnloadTime, UCHAR StepRateTime, BOOLEAN NonDma) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwRecalibrate(PDRIVE_INFO p) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwRecalibrateResult(PCONTROLLER_INFO p) { return STATUS_SUCCESS; }
NTSTATUS NTAPI HwSenseInterruptStatus(PCONTROLLER_INFO p) { return STATUS_SUCCESS; }

/* Stepping the head clears the change line, but only with a disk in the drive */
NTSTATUS NTAPI HwSeek(PDRIVE_INFO DriveInfo, UCHAR Cylinder)
{
    if (bMedia) bChangeLine = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI HwDiskChanged(PDRIVE_INFO DriveInfo, PBOOLEAN DiskChanged)
{
    *DiskChanged = bChangeLine;
    return STATUS_SUCCESS;
}

static CONTROLLER_INFO Controller;
static DRIVE_INFO Drive;
static DEVICE_OBJECT Device;
static VPB Vpb;
static ULONG Count, Length;

static NTSTATUS Check(ULONG Code, UCHAR Flags, ULONG OutputLength)
{
    struct { IRP Irp; IO_STACK_LOCATION Stack; } Request = {0};

    Request.Irp.Tail.Overlay.CurrentStackLocation = &Request.Stack;
    Request.Irp.AssociatedIrp.SystemBuffer = &Count;
    Request.Stack.MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Request.Stack.Flags = Flags;
    Request.Stack.Parameters.DeviceIoControl.IoControlCode = Code;
    Request.Stack.Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    Count = 0xCCCCCCCC;
    cCompleted = 0;
    DeviceIoctlPassive(&Drive, &Request.Irp);
    HOST_CHECK(cCompleted == 1);
    Length = (ULONG)Request.Irp.IoStatus.Information;
    return Request.Irp.IoStatus.Status;
}

static void TestCode(const char *What, ULONG Code)
{
    memset(&Controller, 0, sizeof(Controller));
    memset(&Drive, 0, sizeof(Drive));
    memset(&Device, 0, sizeof(Device));
    Drive.ControllerInfo = &Controller;
    Drive.DeviceObject = &Device;
    Drive.DiskChangeCount = 4;
    Device.Vpb = &Vpb;
    Vpb.Flags = VPB_MOUNTED;
    bMedia = TRUE;
    bChangeLine = FALSE;

    HOST_CHECK_MSG(Check(Code, 0, sizeof(ULONG)) == STATUS_SUCCESS && Length == sizeof(ULONG) && Count == 4, "%s: same disk", What);
    HOST_CHECK_MSG(Check(Code, 0, 0) == STATUS_SUCCESS && Length == 0, "%s: no buffer", What);
    HOST_CHECK_MSG(Check(Code, 0, 2) == STATUS_BUFFER_TOO_SMALL && Length == 0, "%s: small buffer", What);

    /* Another disk: everyone is told to verify until the file system has done so */
    bChangeLine = TRUE;
    HOST_CHECK_MSG(Check(Code, 0, sizeof(ULONG)) == STATUS_VERIFY_REQUIRED && (Device.Flags & DO_VERIFY_VOLUME), "%s: swap", What);
    HOST_CHECK_MSG(Check(Code, 0, sizeof(ULONG)) == STATUS_VERIFY_REQUIRED, "%s: still unverified", What);

    /* The file system's own check gets through and sees that the disk is a new one */
    HOST_CHECK_MSG(Check(Code, SL_OVERRIDE_VERIFY_VOLUME, sizeof(ULONG)) == STATUS_SUCCESS && Length == sizeof(ULONG) && Count == 5, "%s: verify", What);

    /* No disk at all */
    bMedia = FALSE;
    bChangeLine = TRUE;
    HOST_CHECK_MSG(Check(Code, SL_OVERRIDE_VERIFY_VOLUME, sizeof(ULONG)) == STATUS_NO_MEDIA_IN_DEVICE, "%s: empty", What);
}

int main(void)
{
    TestCode("IOCTL_DISK_CHECK_VERIFY", IOCTL_DISK_CHECK_VERIFY);
    TestCode("IOCTL_STORAGE_CHECK_VERIFY", IOCTL_STORAGE_CHECK_VERIFY);
    TestCode("IOCTL_STORAGE_CHECK_VERIFY2", IOCTL_STORAGE_CHECK_VERIFY2);
    return HOST_CHECK_DONE();
}
