/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A request that raises is finished with the IRP context that was created for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/cdfs/cddata.c"
#include <hostrt.h>

static IRP_CONTEXT Context;
static ULONG Creations, Cleanups;

static PIRP TopLevelIrp;

PIRP NTAPI IoGetTopLevelIrp(VOID)
{
    return TopLevelIrp;
}

VOID NTAPI IoSetTopLevelIrp(PIRP Irp)
{
    TopLevelIrp = Irp;
}

VOID NTAPI IoGetStackLimits(PULONG_PTR LowLimit, PULONG_PTR HighLimit)
{
    *LowLimit = 0;
    *HighLimit = MAXULONG_PTR;
}

BOOLEAN NTAPI FsRtlIsNtstatusExpected(NTSTATUS Status)
{
    return TRUE;
}

PIRP_CONTEXT CdCreateIrpContext(PIRP Irp, BOOLEAN Wait)
{
    Creations++;
    Context.NodeTypeCode = CDFS_NTC_IRP_CONTEXT;
    Context.NodeByteSize = sizeof(Context);
    Context.Irp = Irp;
    Context.MajorFunction = IRP_MJ_CREATE;
    return &Context;
}


VOID CdCleanupIrpContext(PIRP_CONTEXT IrpContext, BOOLEAN Post)
{
    HOST_CHECK_MSG(IrpContext == &Context, "IRP context %p was cleaned up", IrpContext);
    Cleanups++;
}

NTSTATUS CdCommonCreate(PIRP_CONTEXT IrpContext, PIRP Irp)
{
    IrpContext->ExceptionStatus = STATUS_FILE_CORRUPT_ERROR;
    ExRaiseStatus(STATUS_FILE_CORRUPT_ERROR);
}

int main(void)
{
    static DEVICE_OBJECT Device;
    NTSTATUS Status;
    PIRP Irp = IoAllocateIrp(1, FALSE);

    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_CREATE;
    Status = CdFsdDispatch(&Device, Irp);
    HOST_CHECK_MSG(Status == STATUS_FILE_CORRUPT_ERROR, "the request returned 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(Creations == 1, "%u IRP contexts were created", (unsigned)Creations);
    HOST_CHECK_MSG(Cleanups == 1, "the IRP context was cleaned up %u times", (unsigned)Cleanups);
    return HOST_CHECK_DONE();
}
