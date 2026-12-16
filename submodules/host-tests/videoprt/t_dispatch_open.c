/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The video port opens an adapter only once its miniport found it, and never a monitor device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/dispatch.c"
#include <hostrt.h>

PKPROCESS CsrProcess;

static KPROCESS Process;
static LONG ProcessReferences;
static BOOLEAN NoHardware, AddressSpaceFails;
static ULONG Completed;

PEPROCESS NTAPI IoGetCurrentProcess(VOID)
{
    return (PEPROCESS)&Process;
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &Process);
    return ++ProcessReferences;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &Process);
    return --ProcessReferences;
}

NTSTATUS NTAPI IntInitializeVideoAddressSpace(VOID)
{
    return AddressSpaceFails ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE ThreadHandle, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                                    HANDLE ProcessHandle, PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine,
                                    PVOID StartContext)
{
    return STATUS_NOT_IMPLEMENTED;
}

VOID NTAPI InbvNotifyDisplayOwnershipLost(INBV_RESET_DISPLAY_PARAMETERS Callback)
{
}

VP_STATUS NTAPI VideoPortEnumerateChildren(PVOID HwDeviceExtension, PVOID Reserved)
{
    return NO_ERROR;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    Completed++;
}

static BOOLEAN NTAPI HwInitialize(PVOID HwDeviceExtension)
{
    return !NoHardware;
}

static VIDEO_PORT_DRIVER_EXTENSION Driver;
static VIDEO_PORT_DEVICE_EXTENSION Adapter;
static DEVICE_OBJECT AdapterDevice = { .DeviceExtension = &Adapter };

static NTSTATUS Open(const char *Name, BOOLEAN Fdo, VP_ADAPTER_STATE State)
{
    IRP Irp;
    NTSTATUS Status;

    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Adapter.Common.Fdo = Fdo;
    Adapter.DriverExtension = &Driver;
    VpSetAdapterState(&Adapter, State);
    Driver.InitializationData.HwInitialize = HwInitialize;
    CsrProcess = NULL;
    ProcessReferences = 0;
    Completed = 0;

    Status = IntVideoPortDispatchOpen(&AdapterDevice, &Irp);
    HOST_CHECK_MSG(Completed == 1, "%s: the open is completed once", Name);
    HOST_CHECK_MSG(Irp.IoStatus.Status == Status, "%s: the open completes with its status", Name);
    return Status;
}

int main(void)
{
    NTSTATUS Status;

    Status = Open("found", TRUE, VpAdapterStarted);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "an open of a found adapter fails with 0x%08x", Status);
    HOST_CHECK_MSG(CsrProcess == &Process && ProcessReferences == 1, "the first open records its process");
    HOST_CHECK_MSG(Adapter.DeviceOpened == 1, "a found adapter is opened");

    Status = Open("not found", TRUE, VpAdapterAdded);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_READY, "an open of an adapter not found yet gives 0x%08x", Status);
    HOST_CHECK_MSG(CsrProcess == NULL && ProcessReferences == 0, "an adapter not found yet records no process");
    HOST_CHECK_MSG(Adapter.DeviceOpened == 0, "an adapter not found yet is not opened");

    Status = Open("removed", TRUE, VpAdapterRemoved);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_READY, "an open of a removed adapter gives 0x%08x", Status);
    HOST_CHECK_MSG(CsrProcess == NULL && ProcessReferences == 0, "a removed adapter records no process");
    HOST_CHECK_MSG(Adapter.DeviceOpened == 0, "a removed adapter is not opened");

    Status = Open("monitor", FALSE, VpAdapterStarted);
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "an open of a monitor device gives 0x%08x", Status);
    HOST_CHECK_MSG(CsrProcess == NULL && ProcessReferences == 0, "a monitor device records no process");
    HOST_CHECK_MSG(Adapter.DeviceOpened == 0, "a monitor device is not opened");

    NoHardware = TRUE;
    Status = Open("no hardware", TRUE, VpAdapterStarted);
    NoHardware = FALSE;
    HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL, "an open whose hardware does not initialize gives 0x%08x", Status);
    HOST_CHECK_MSG(Adapter.DeviceOpened == 0, "an adapter whose hardware does not initialize is not opened");

    AddressSpaceFails = TRUE;
    Status = Open("no address space", TRUE, VpAdapterStarted);
    AddressSpaceFails = FALSE;
    HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL, "an open without a video address space gives 0x%08x", Status);
    HOST_CHECK_MSG(CsrProcess == NULL && ProcessReferences == 0, "a failed address space releases the process");
    HOST_CHECK_MSG(Adapter.DeviceOpened == 0, "an adapter without a video address space is not opened");

    return HOST_CHECK_DONE();
}
