/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A secondary head, which is attached to no device, completes the PnP requests a primary one passes down
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/dispatch.c"
#include <hostrt.h>

static DEVICE_OBJECT Lower;
static int Forwarded, ForwardedNowhere, Completed;
static NTSTATUS CompletedStatus;

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    Completed++;
    CompletedStatus = Irp->IoStatus.Status;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    if (DeviceObject == &Lower)
        Forwarded++;
    else
        ForwardedNowhere++;
    return STATUS_SUCCESS;
}

static VOID Check(const char *Name, UCHAR Minor, PDEVICE_OBJECT Next)
{
    static VIDEO_PORT_DEVICE_EXTENSION Adapter;
    DEVICE_OBJECT Device = { .DeviceExtension = &Adapter };
    IO_STACK_LOCATION Stack[2];
    IRP Irp;
    NTSTATUS Status;

    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(Stack, sizeof(Stack));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Adapter.Common.Fdo = TRUE;
    Adapter.NextDeviceObject = Next;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack[1];
    Irp.CurrentLocation = 2;
    Irp.StackCount = 2;
    Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack[1].MajorFunction = IRP_MJ_PNP;
    Stack[1].MinorFunction = Minor;
    Stack[1].Parameters.QueryDeviceRelations.Type = TargetDeviceRelation;
    Forwarded = ForwardedNowhere = Completed = 0;
    CompletedStatus = STATUS_SUCCESS;

    Status = IntVideoPortDispatchPnp(&Device, &Irp);

    HOST_CHECK_MSG(ForwardedNowhere == 0, "%s: a request is passed to a device that does not exist", Name);
    if (Next)
    {
        HOST_CHECK_MSG(Forwarded == 1 && Completed == 0, "%s: a primary head passes the request down once", Name);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the answer of the lower device is returned", Name);
    }
    else
    {
        HOST_CHECK_MSG(Completed == 1, "%s: a secondary head completes the request %d times", Name, Completed);
        HOST_CHECK_MSG(Status == STATUS_NOT_SUPPORTED && CompletedStatus == STATUS_NOT_SUPPORTED,
                       "%s: a secondary head answers 0x%08x", Name, (unsigned)Status);
    }
}

int main(void)
{
    Check("target relation", IRP_MN_QUERY_DEVICE_RELATIONS, &Lower);
    Check("interface", IRP_MN_QUERY_INTERFACE, &Lower);
    Check("target relation", IRP_MN_QUERY_DEVICE_RELATIONS, NULL);
    Check("interface", IRP_MN_QUERY_INTERFACE, NULL);
    return HOST_CHECK_DONE();
}
