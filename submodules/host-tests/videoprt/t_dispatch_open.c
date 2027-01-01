/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The video port opens an adapter only once its miniport found it, never a monitor device, and initializes it on the first open alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/dispatch.c"
#include <libernt/win32kagp.h>
#include <hostrt.h>

PKPROCESS CsrProcess;
LIST_ENTRY HwResetAdaptersList;
KSPIN_LOCK HwResetAdaptersLock;

static KPROCESS Process;
static LONG ProcessReferences;
static BOOLEAN NoHardware;
static ULONG Completed;
static ULONG Initializations;
static ULONG Enumerations;
static LONG LockDepth;
static NTSTATUS Open(const char *Name, BOOLEAN Fdo, VP_ADAPTER_STATE State);

static VIDEO_PORT_DRIVER_EXTENSION Driver;
static VIDEO_PORT_DEVICE_EXTENSION Adapter;
static DEVICE_OBJECT AdapterDevice = { .DeviceExtension = &Adapter };

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &Adapter.DeviceLock);
    HOST_CHECK(Timeout == NULL);
    LockDepth++;
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &Adapter.DeviceLock);
    HOST_CHECK(LockDepth > 0);
    LockDepth--;
    return 0;
}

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

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE ThreadHandle, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                                    HANDLE ProcessHandle, PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine,
                                    PVOID StartContext)
{
    return STATUS_NOT_IMPLEMENTED;
}

BOOLEAN FASTCALL KeTestSpinLock(PKSPIN_LOCK SpinLock)
{
    HOST_CHECK(SpinLock == &HwResetAdaptersLock);
    return TRUE;
}

VOID NTAPI InbvNotifyDisplayOwnershipLost(INBV_RESET_DISPLAY_PARAMETERS Callback)
{
}

VP_STATUS NTAPI VideoPortEnumerateChildren(PVOID HwDeviceExtension, PVOID Reserved)
{
    Enumerations++;
    return NO_ERROR;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    Completed++;
}

static LONG AgpReferences;
static NTSTATUS AgpStatus;

static VOID NTAPI AgpReference(PVOID Context) { HOST_CHECK(Context == &Adapter.MiniPortDeviceExtension); AgpReferences++; }
static VOID NTAPI AgpDereference(PVOID Context) { HOST_CHECK(Context == &Adapter.MiniPortDeviceExtension); AgpReferences--; }
static VOID NTAPI AgpReleasePhysical(PVOID Context, PVOID Reservation) { HOST_CHECK(Context == Reservation); }

NTSTATUS NTAPI IntAgpGetInterface(PVOID HwDeviceExtension, PINTERFACE Interface)
{
    PVIDEO_PORT_AGP_INTERFACE Agp = (PVIDEO_PORT_AGP_INTERFACE)Interface;

    HOST_CHECK_MSG(LockDepth == 1, "the AGP interface is asked for with the device lock held");
    HOST_CHECK(Interface->Version == VIDEO_PORT_AGP_INTERFACE_VERSION_1 && Interface->Size == sizeof(*Agp));
    if (!NT_SUCCESS(AgpStatus))
        return AgpStatus;
    Agp->Context = HwDeviceExtension;
    Agp->InterfaceReference = AgpReference;
    Agp->InterfaceDereference = AgpDereference;
    Agp->AgpReleasePhysical = AgpReleasePhysical;
    Agp->AgpAllocationLimit = 0x123456789ull;
    AgpReference(Agp->Context);
    return STATUS_SUCCESS;
}

static NTSTATUS AskAgp(KPROCESSOR_MODE Mode, PWIN32K_AGP_SERVICES Services, ULONG Length, PULONG_PTR Information)
{
    struct { IRP Irp; IO_STACK_LOCATION Stack[2]; } Request;
    NTSTATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Irp.CurrentLocation = 1;
    Request.Irp.StackCount = 1;
    Request.Irp.Tail.Overlay.CurrentStackLocation = &Request.Stack[0];
    Request.Irp.RequestorMode = Mode;
    Request.Irp.AssociatedIrp.SystemBuffer = Services;
    Request.Irp.IoStatus.Information = 99;
    Request.Stack[0].MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Request.Stack[0].Parameters.DeviceIoControl.IoControlCode = IOCTL_VIDEO_GET_WIN32K_AGP_SERVICES;
    Request.Stack[0].Parameters.DeviceIoControl.OutputBufferLength = Length;
    Status = IntVideoPortDispatchDeviceControl(&AdapterDevice, &Request.Irp);
    HOST_CHECK(Request.Irp.IoStatus.Status == Status && LockDepth == 0);
    *Information = Request.Irp.IoStatus.Information;
    return Status;
}

static VOID TestAgpServices(VOID)
{
    WIN32K_AGP_SERVICES Services;
    ULONG_PTR Information;

    HOST_CHECK(Open("agp", TRUE, VpAdapterStarted) == STATUS_SUCCESS);
    RtlFillMemory(&Services, sizeof(Services), 0xee);
    HOST_CHECK_MSG(AskAgp(UserMode, &Services, sizeof(Services), &Information) == STATUS_ACCESS_DENIED,
                   "a program does not get the AGP services");
    HOST_CHECK(Information == 0 && AgpReferences == 0 && *(PUCHAR)&Services == 0xee);
    HOST_CHECK_MSG(AskAgp(KernelMode, &Services, sizeof(Services) - 1, &Information) == STATUS_BUFFER_TOO_SMALL,
                   "a short buffer is refused");
    HOST_CHECK(Information == 0 && AgpReferences == 0 && *(PUCHAR)&Services == 0xee);
    AgpStatus = STATUS_NOT_SUPPORTED;
    HOST_CHECK_MSG(AskAgp(KernelMode, &Services, sizeof(Services), &Information) == STATUS_NOT_SUPPORTED,
                   "a display without AGP has no services");
    HOST_CHECK(Information == 0 && AgpReferences == 0);
    AgpStatus = STATUS_SUCCESS;
    HOST_CHECK_MSG(AskAgp(KernelMode, &Services, sizeof(Services), &Information) == STATUS_SUCCESS, "win32k gets the services");
    HOST_CHECK(Information == sizeof(Services) && AgpReferences == 1);
    HOST_CHECK(Services.Context == &Adapter.MiniPortDeviceExtension && Services.Reference == AgpReference &&
               Services.Dereference == AgpDereference && Services.Agp.AgpReleasePhysical == AgpReleasePhysical &&
               Services.Agp.AllocationLimit == 0x123456789ull);
    Services.Dereference(Services.Context);
    HOST_CHECK(AskAgp(KernelMode, &Services, sizeof(Services), &Information) == STATUS_SUCCESS && AgpReferences == 1);
    VpSetAdapterState(&Adapter, VpAdapterRemoved);
    HOST_CHECK_MSG(AskAgp(KernelMode, &Services, sizeof(Services), &Information) == STATUS_DEVICE_NOT_READY && AgpReferences == 1,
                   "a removed adapter has no services");
}

static BOOLEAN NTAPI HwInitialize(PVOID HwDeviceExtension)
{
    HOST_CHECK_MSG(LockDepth == 1, "the miniport initializes with the device lock held");
    HOST_CHECK_MSG(Adapter.DeviceOpened == 0, "the miniport initializes an adapter that is open %u times", Adapter.DeviceOpened);
    Initializations++;
    return !NoHardware;
}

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
    Initializations = 0;
    Enumerations = 0;

    Status = IntVideoPortDispatchOpen(&AdapterDevice, &Irp);
    HOST_CHECK_MSG(Completed == 1, "%s: the open is completed once", Name);
    HOST_CHECK_MSG(Irp.IoStatus.Status == Status, "%s: the open completes with its status", Name);
    HOST_CHECK_MSG(LockDepth == 0, "%s: the open releases the device lock", Name);
    return Status;
}

static NTSTATUS OpenAgain(VOID)
{
    IRP Irp;

    RtlZeroMemory(&Irp, sizeof(Irp));
    return IntVideoPortDispatchOpen(&AdapterDevice, &Irp);
}

static VOID Close(VOID)
{
    IRP Irp;

    RtlZeroMemory(&Irp, sizeof(Irp));
    HOST_CHECK(IntVideoPortDispatchClose(&AdapterDevice, &Irp) == STATUS_SUCCESS);
    HOST_CHECK_MSG(LockDepth == 0, "a close releases the device lock");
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

    InitializeListHead(&HwResetAdaptersList);
    Status = Open("first", TRUE, VpAdapterStarted);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Initializations == 1, "the first open initializes the adapter once");
    HOST_CHECK_MSG(Enumerations == 1, "the first open enumerates the monitors once");

    Status = OpenAgain();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "an open of an adapter in use fails with 0x%08x", Status);
    HOST_CHECK_MSG(Initializations == 1, "an open of an adapter in use initializes it again");
    HOST_CHECK_MSG(Enumerations == 1, "an open of an adapter in use enumerates its monitors again");
    HOST_CHECK_MSG(Adapter.DeviceOpened == 2, "an adapter opened twice counts %u opens", Adapter.DeviceOpened);

    Close();
    HOST_CHECK_MSG(Adapter.DeviceOpened == 1, "an adapter with one open left counts %u", Adapter.DeviceOpened);
    Status = OpenAgain();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Initializations == 1, "an adapter still in use is not initialized again");

    Close();
    Close();
    HOST_CHECK_MSG(Adapter.DeviceOpened == 0, "a closed adapter counts %u opens", Adapter.DeviceOpened);
    Status = OpenAgain();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Initializations == 2, "the first open after the last close initializes the adapter");

    TestAgpServices();

    return HOST_CHECK_DONE();
}
