/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The thread that serves a virtual disk runs above every program before it takes a request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/vhdmp/vhdmp.c"
#include <hostrt.h>
#include <setjmp.h>

static jmp_buf Ended;
static ULONG_PTR Worker;
static KPRIORITY Priority = 8, WaitPriority = -1, CompletionPriority = -1;
static int Completions;

PKTHREAD NTAPI KeGetCurrentThread(VOID)
{
    return (PKTHREAD)&Worker;
}

KPRIORITY NTAPI KeSetPriorityThread(PKTHREAD Thread, KPRIORITY NewPriority)
{
    KPRIORITY Old = Priority;

    HOST_CHECK_MSG(Thread == (PKTHREAD)&Worker, "the priority of another thread was changed");
    Priority = NewPriority;
    return Old;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    if (WaitPriority == -1)
        WaitPriority = Priority;
    return STATUS_SUCCESS;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    Completions++;
    CompletionPriority = Priority;
}

NTSTATUS NTAPI PsTerminateSystemThread(NTSTATUS ExitStatus)
{
    longjmp(Ended, 1);
}

int main(void)
{
    static VHDMP_DISK Disk;
    static SCSI_REQUEST_BLOCK Srb;
    static IRP Irp;
    static IO_STACK_LOCATION Stack[2];

    KeInitializeSpinLock(&Disk.QueueLock);
    InitializeListHead(&Disk.Queue);
    Irp.StackCount = 2;
    Irp.CurrentLocation = 2;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack[1];
    Stack[1].MajorFunction = IRP_MJ_SCSI;
    Stack[1].Parameters.Scsi.Srb = &Srb;
    InsertTailList(&Disk.Queue, &Irp.Tail.Overlay.ListEntry);
    Disk.Stopping = TRUE;

    if (!setjmp(Ended))
        VhdmpWorker(&Disk);

    HOST_CHECK_MSG(Completions == 1, "the queued request was completed %d times", Completions);
    HOST_CHECK_MSG(WaitPriority == LOW_REALTIME_PRIORITY, "the worker first waits at priority %d", (int)WaitPriority);
    HOST_CHECK_MSG(CompletionPriority == LOW_REALTIME_PRIORITY, "the worker serves a request at priority %d",
                   (int)CompletionPriority);
    return HOST_CHECK_DONE();
}
