/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A query that raises after it took the file lock releases it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/cdfs/fileinfo.c"
#include <hostrt.h>

static ERESOURCE FileResource;
static FCB File;

TYPE_OF_OPEN CdDecodeFileObject(PIRP_CONTEXT IrpContext, PFILE_OBJECT FileObject, PFCB *Fcb, PCCB *Ccb)
{
    *Fcb = &File;
    *Ccb = NULL;
    return UserFileOpen;
}

BOOLEAN CdAcquireResource(PIRP_CONTEXT IrpContext, PERESOURCE Resource, BOOLEAN IgnoreWait, TYPE_OF_ACQUIRE Type)
{
    return ExAcquireResourceSharedLite(Resource, TRUE);
}

/* The disc was changed */
BOOLEAN CdVerifyFcbOperation(PIRP_CONTEXT IrpContext, PFCB Fcb)
{
    HOST_CHECK_MSG(FileResource.ActiveCount == 1, "the file is checked without its lock");
    ExRaiseStatus(STATUS_VERIFY_REQUIRED);
}

int main(void)
{
    static IRP_CONTEXT Context;
    static FILE_OBJECT FileObject;
    PIRP Irp = IoAllocateIrp(1, FALSE);
    volatile NTSTATUS Raised = STATUS_SUCCESS;

    ExInitializeResourceLite(&FileResource);
    File.Resource = &FileResource;
    File.FcbState = FCB_STATE_INITIALIZED;
    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->FileObject = &FileObject;

    _SEH2_TRY
    {
        CdCommonQueryInfo(&Context, Irp);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Raised = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    HOST_CHECK_MSG(Raised == STATUS_VERIFY_REQUIRED, "the query raised 0x%08X", (unsigned)Raised);
    HOST_CHECK_MSG(FileResource.ActiveCount == 0, "the file lock is left held");
    return HOST_CHECK_DONE();
}
