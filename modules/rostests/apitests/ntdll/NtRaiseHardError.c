/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A hard error returns to a thread or a process that handles critical errors itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void
CheckResponse(ULONG ProcessMode, ULONG ThreadMode, ULONG Expected)
{
    UNICODE_STRING Text = RTL_CONSTANT_STRING(L"Hard error test"), Caption = RTL_CONSTANT_STRING(L"LiberNT");
    ULONG_PTR Parameters[4] = { (ULONG_PTR)&Text, (ULONG_PTR)&Caption, 0, 1 };
    ULONG Response = 0xdeadbeef, OldThreadMode;
    UINT OldProcessMode;
    NTSTATUS Status;

    OldProcessMode = SetErrorMode(ProcessMode);
    Status = RtlSetThreadErrorMode(ThreadMode, &OldThreadMode);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Status = NtRaiseHardError(STATUS_SERVICE_NOTIFICATION, ARRAYSIZE(Parameters), 3, Parameters,
                              OptionOkNoWait, &Response);
    RtlSetThreadErrorMode(OldThreadMode, NULL);
    SetErrorMode(OldProcessMode);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Response == Expected, "process mode %#lx, thread mode %#lx: response %lu instead of %lu\n",
       ProcessMode, ThreadMode, Response, Expected);
}

START_TEST(NtRaiseHardError)
{
    CheckResponse(0, 0, ResponseOk);
    CheckResponse(0, RTL_SEM_NOGPFAULTERRORBOX, ResponseOk);
    CheckResponse(SEM_FAILCRITICALERRORS, 0, ResponseReturnToCaller);
    CheckResponse(0, RTL_SEM_FAILCRITICALERRORS, ResponseReturnToCaller);
    CheckResponse(SEM_FAILCRITICALERRORS, RTL_SEM_FAILCRITICALERRORS, ResponseReturnToCaller);
}
