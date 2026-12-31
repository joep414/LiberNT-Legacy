/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the status of a request after its hard error was answered or was not shown at all
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/ioerrlog.c"
#include <hostrt.h>

static DEVICE_OBJECT Device;
static ULONG Answer, Completed;

NTSTATUS NTAPI ExRaiseHardError(NTSTATUS ErrorStatus, ULONG NumberOfParameters, ULONG UnicodeStringParameterMask,
                                PULONG_PTR Parameters, ULONG ValidResponseOptions, PULONG Response)
{
    (void)Parameters;
    HOST_CHECK(ErrorStatus == STATUS_DEVICE_NOT_READY && NumberOfParameters == 1 && UnicodeStringParameterMask == 1);
    HOST_CHECK(ValidResponseOptions == OptionCancelTryContinue);
    *Response = Answer;
    return STATUS_SUCCESS;
}

#undef IoCompleteRequest
VOID NTAPI IoCompleteRequest(PIRP Irp, CCHAR PriorityBoost) { (void)Irp; (void)PriorityBoost; Completed++; }
VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost) { (void)Irp; (void)PriorityBoost; Completed++; }

static void Check(ULONG Response, NTSTATUS Before, NTSTATUS Want, int Line)
{
    struct { IRP Irp; IO_STACK_LOCATION Stack[2]; } Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Irp.StackCount = Request.Irp.CurrentLocation = 1;
    Request.Irp.Tail.Overlay.CurrentStackLocation = Request.Stack;
    Request.Irp.Tail.Overlay.Thread = PsGetCurrentThread();
    Request.Irp.IoStatus.Status = Before;
    Request.Irp.IoStatus.Information = 5;
    Answer = Response;
    Completed = 0;
    IoRaiseHardError(&Request.Irp, NULL, &Device);
    HOST_CHECK_MSG(Request.Irp.IoStatus.Status == Want, "line %d: status %08x, not %08x", Line,
                   (unsigned)Request.Irp.IoStatus.Status, (unsigned)Want);
    HOST_CHECK(Request.Irp.IoStatus.Information == 0 && Completed == 1);
}

int main(void)
{
    Check(ResponseCancel, STATUS_NO_MEDIA_IN_DEVICE, STATUS_CANCELLED, __LINE__);
    Check(ResponseTryAgain, STATUS_NO_MEDIA_IN_DEVICE, STATUS_VERIFY_REQUIRED, __LINE__);
    Check(ResponseContinue, STATUS_NO_MEDIA_IN_DEVICE, STATUS_VERIFY_REQUIRED, __LINE__);

    /* The program asked for errors not to be shown: it gets the error itself */
    Check(ResponseReturnToCaller, STATUS_NO_MEDIA_IN_DEVICE, STATUS_NO_MEDIA_IN_DEVICE, __LINE__);
    Check(ResponseReturnToCaller, STATUS_DEVICE_NOT_READY, STATUS_DEVICE_NOT_READY, __LINE__);

    /* A driver that left no error must not make the request succeed */
    Check(ResponseReturnToCaller, STATUS_SUCCESS, STATUS_CANCELLED, __LINE__);
    return HOST_CHECK_DONE();
}
