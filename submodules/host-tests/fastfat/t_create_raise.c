/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An open that finds another disk in the drive is handled with its IRP context, so the volume is verified
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/fastfat/create.c"
#include <hostrt.h>

FAT_DATA FatData;
BOOLEAN FatTestRaisedStatus;

static IRP_CONTEXT Context;
static ULONG Creations, Handled;
static VOLUME_DEVICE_OBJECT Volume;

BOOLEAN FatIsIrpTopLevel(PIRP Irp) { return FALSE; }

PIRP_CONTEXT FatCreateIrpContext(PIRP Irp, BOOLEAN Wait)
{
    Creations++;
    Context.NodeTypeCode = FAT_NTC_IRP_CONTEXT;
    Context.NodeByteSize = sizeof(Context);
    Context.OriginatingIrp = Irp;
    Context.MajorFunction = IRP_MJ_CREATE;
    return &Context;
}

BOOLEAN FatAcquireExclusiveVcb_Real(PIRP_CONTEXT IrpContext, PVCB Vcb, BOOLEAN NoOpCheck)
{
    return ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
}

NTSTATUS NTAPI KeExpandKernelStackAndCalloutEx(PEXPAND_STACK_CALLOUT Callout, PVOID Parameter, SIZE_T Size, BOOLEAN Wait, PVOID CalloutContext)
{
    Callout(Parameter);
    return STATUS_SUCCESS;
}

/* The disk was changed */
VOID FatVerifyVcb(PIRP_CONTEXT IrpContext, PVCB Vcb)
{
    HOST_CHECK_MSG(Vcb->Resource.ActiveCount == 1, "the volume is checked without its lock");
    ExRaiseStatus(STATUS_VERIFY_REQUIRED);
}

VOID FatUnpinRepinnedBcbs(PIRP_CONTEXT IrpContext) { }
VOID FatFreeStringBuffer(PVOID String) { }

ULONG FatExceptionFilter(PIRP_CONTEXT IrpContext, PEXCEPTION_POINTERS ExceptionPointer)
{
    HOST_CHECK_MSG(IrpContext == &Context, "the filter was given IRP context %p", IrpContext);
    return EXCEPTION_EXECUTE_HANDLER;
}

NTSTATUS FatProcessException(PIRP_CONTEXT IrpContext, PIRP Irp, NTSTATUS ExceptionCode)
{
    HOST_CHECK_MSG(IrpContext == &Context, "the error was handled with IRP context %p", IrpContext);
    HOST_CHECK_MSG(ExceptionCode == STATUS_VERIFY_REQUIRED, "the error is 0x%08X", (unsigned)ExceptionCode);
    Handled++;
    return ExceptionCode;
}

int main(void)
{
    static FILE_OBJECT FileObject;
    static IO_SECURITY_CONTEXT Security;
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;

    ExInitializeResourceLite(&Volume.Vcb.Resource);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_CREATE;
    Stack->DeviceObject = &Volume.DeviceObject;
    Stack->FileObject = &FileObject;
    Stack->Parameters.Create.SecurityContext = &Security;
    Stack->Parameters.Create.Options = FILE_OPEN << 24;

    HOST_CHECK(FatFsdCreate(&Volume, Irp) == STATUS_VERIFY_REQUIRED);
    HOST_CHECK_MSG(Creations == 1 && Handled == 1, "%u IRP contexts were created, %u errors handled", (unsigned)Creations, (unsigned)Handled);
    HOST_CHECK_MSG(Volume.Vcb.Resource.ActiveCount == 0, "the volume lock is left held");
    return HOST_CHECK_DONE();
}
