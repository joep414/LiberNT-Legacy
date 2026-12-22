/*
 * PROJECT:     LiberNT DMap direct memory mapper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Maps the register BARs of the Intel Quark X1000 I2C/GPIO and SPI controllers into one user process
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <ntifs.h>
#include <wdf.h>
#include <ntstrsafe.h>
#include <initguid.h>
#include <pseh/pseh2.h>

#define NDEBUG
#include <debug.h>

#include "dmappub.h"
#include "dmaphw.h"

#define DMAP_TAG 'pamD'

typedef struct _DMAP_BAR
{
    PHYSICAL_ADDRESS Physical;
    ULONG Length;
    PVOID Kernel;
    PMDL Mdl;
    SHARE_ACCESS Share;
} DMAP_BAR, *PDMAP_BAR;

typedef struct _DMAP_DEVICE
{
    WDFDEVICE Device;
    ULONG BarCount;
    DMAP_BAR Bars[DMAP_MAX_BARS];
    ULONG Opens;
    ULONG Mappings;
} DMAP_DEVICE, *PDMAP_DEVICE;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DMAP_DEVICE, DmapGetDevice)

typedef struct _DMAP_MAPPING
{
    LIST_ENTRY Link;
    PDMAP_DEVICE Owner;
    ULONG Bar;
    PEPROCESS Process;
    HANDLE ProcessId;
    PVOID UserVa;
} DMAP_MAPPING, *PDMAP_MAPPING;

typedef struct _DMAP_FILE
{
    ULONG Bar;
    BOOLEAN Opened;
    PDMAP_MAPPING Mapping;
} DMAP_FILE, *PDMAP_FILE;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DMAP_FILE, DmapGetFile)

static FAST_MUTEX DmapLock;
static LIST_ENTRY DmapMappings;
static LONG DmapDeviceCount;
static BOOLEAN DmapNotifyRegistered;

static VOID
DmapUnmapLocked(
    _Inout_ PDMAP_MAPPING Mapping)
{
    KAPC_STATE ApcState;
    PDMAP_BAR Bar;

    ASSERT(DmapLock.Owner == KeGetCurrentThread());
    if (Mapping->UserVa == NULL)
        return;

    ASSERT(Mapping->Owner != NULL);
    ASSERT(Mapping->Bar < Mapping->Owner->BarCount);
    Bar = &Mapping->Owner->Bars[Mapping->Bar];
    ASSERT(Bar->Mdl != NULL);
    ASSERT(Mapping->Owner->Mappings != 0);

    if (PsGetCurrentProcess() == Mapping->Process)
    {
        MmUnmapLockedPages(Mapping->UserVa, Bar->Mdl);
    }
    else
    {
        KeStackAttachProcess((PRKPROCESS)Mapping->Process, &ApcState);
        MmUnmapLockedPages(Mapping->UserVa, Bar->Mdl);
        KeUnstackDetachProcess(&ApcState);
    }

    DPRINT1("DMap: unmapped BAR %lu from process %p\n", Mapping->Bar, Mapping->ProcessId);
    Mapping->UserVa = NULL;
    Mapping->Owner->Mappings--;
}

static VOID
NTAPI
DmapProcessNotify(
    _In_ HANDLE ParentId,
    _In_ HANDLE ProcessId,
    _In_ BOOLEAN Create)
{
    PLIST_ENTRY Entry;

    UNREFERENCED_PARAMETER(ParentId);

    if (Create)
        return;

    ExAcquireFastMutex(&DmapLock);
    for (Entry = DmapMappings.Flink; Entry != &DmapMappings; Entry = Entry->Flink)
    {
        PDMAP_MAPPING Mapping = CONTAINING_RECORD(Entry, DMAP_MAPPING, Link);

        if (Mapping->ProcessId == ProcessId)
            DmapUnmapLocked(Mapping);
    }
    ExReleaseFastMutex(&DmapLock);
}

static VOID
DmapReleaseBars(
    _Inout_ PDMAP_DEVICE Context)
{
    PLIST_ENTRY Entry;
    ULONG Index;

    ExAcquireFastMutex(&DmapLock);
    for (Entry = DmapMappings.Flink; Entry != &DmapMappings; Entry = Entry->Flink)
    {
        PDMAP_MAPPING Mapping = CONTAINING_RECORD(Entry, DMAP_MAPPING, Link);

        if (Mapping->Owner == Context)
            DmapUnmapLocked(Mapping);
    }
    ASSERT(Context->Mappings == 0);

    for (Index = 0; Index < DMAP_MAX_BARS; Index++)
    {
        PDMAP_BAR Bar = &Context->Bars[Index];

        if (Bar->Mdl != NULL)
        {
            IoFreeMdl(Bar->Mdl);
            Bar->Mdl = NULL;
        }
        if (Bar->Kernel != NULL)
        {
            MmUnmapIoSpace(Bar->Kernel, Bar->Length);
            Bar->Kernel = NULL;
        }
    }
    ExReleaseFastMutex(&DmapLock);
}

static NTSTATUS
NTAPI
DmapEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PDMAP_DEVICE Context = DmapGetDevice(Device);
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource;
    ULONG BarCount = 0;
    ULONG Index;

    UNREFERENCED_PARAMETER(ResourcesRaw);
    PAGED_CODE();

    for (Index = 0; Index < WdfCmResourceListGetCount(ResourcesTranslated) && BarCount < DMAP_MAX_BARS; Index++)
    {
        PDMAP_BAR Bar;

        Resource = WdfCmResourceListGetDescriptor(ResourcesTranslated, Index);
        if (Resource == NULL || Resource->Type != CmResourceTypeMemory || Resource->u.Memory.Length == 0)
            continue;

        Bar = &Context->Bars[BarCount];
        ASSERT(Bar->Kernel == NULL && Bar->Mdl == NULL);
        Bar->Physical = Resource->u.Memory.Start;
        Bar->Length = Resource->u.Memory.Length;
        Bar->Kernel = MmMapIoSpace(Bar->Physical, Bar->Length, MmNonCached);
        if (Bar->Kernel == NULL)
            goto Failure;
        Bar->Mdl = IoAllocateMdl(Bar->Kernel, Bar->Length, FALSE, FALSE, NULL);
        if (Bar->Mdl == NULL)
            goto Failure;
        MmBuildMdlForNonPagedPool(Bar->Mdl);
        ASSERT(Bar->Mdl->MdlFlags & MDL_IO_SPACE);
        BarCount++;
    }

    if (BarCount == 0)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    ExAcquireFastMutex(&DmapLock);
    Context->BarCount = BarCount;
    ExReleaseFastMutex(&DmapLock);
    DPRINT1("DMap: %lu register BAR(s), first at %I64x length %lx\n",
            BarCount, Context->Bars[0].Physical.QuadPart, Context->Bars[0].Length);
    return STATUS_SUCCESS;

Failure:
    DmapReleaseBars(Context);
    return STATUS_INSUFFICIENT_RESOURCES;
}

static NTSTATUS
NTAPI
DmapEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PDMAP_DEVICE Context = DmapGetDevice(Device);

    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PAGED_CODE();

    DmapReleaseBars(Context);
    ExAcquireFastMutex(&DmapLock);
    Context->BarCount = 0;
    ExReleaseFastMutex(&DmapLock);
    return STATUS_SUCCESS;
}

static NTSTATUS
NTAPI
DmapEvtQueryRemove(
    _In_ WDFDEVICE Device)
{
    PDMAP_DEVICE Context = DmapGetDevice(Device);
    NTSTATUS Status;

    ExAcquireFastMutex(&DmapLock);
    Status = (Context->Opens != 0) ? STATUS_DEVICE_BUSY : STATUS_SUCCESS;
    ExReleaseFastMutex(&DmapLock);
    return Status;
}

static VOID
NTAPI
DmapEvtFileCreate(
    _In_ WDFDEVICE Device,
    _In_ WDFREQUEST Request,
    _In_ WDFFILEOBJECT FileObject)
{
    PDMAP_DEVICE Context = DmapGetDevice(Device);
    PDMAP_FILE File = DmapGetFile(FileObject);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(WdfRequestWdmGetIrp(Request));
    PUNICODE_STRING Name = WdfFileObjectGetFileName(FileObject);
    PFILE_OBJECT WdmFile = WdfFileObjectWdmGetFileObject(FileObject);
    NTSTATUS Status;
    ULONG Bar;

    PAGED_CODE();

    File->Opened = FALSE;
    File->Mapping = NULL;

    ExAcquireFastMutex(&DmapLock);
    if (!DmapParseReference((Name != NULL) ? Name->Buffer : NULL,
                            (Name != NULL) ? Name->Length / sizeof(WCHAR) : 0,
                            Context->BarCount, &Bar))
    {
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    }
    else
    {
        Status = IoCheckShareAccess(Stack->Parameters.Create.SecurityContext->DesiredAccess,
                                    Stack->Parameters.Create.ShareAccess,
                                    WdmFile, &Context->Bars[Bar].Share, TRUE);
        if (NT_SUCCESS(Status))
        {
            File->Bar = Bar;
            File->Opened = TRUE;
            Context->Opens++;
        }
    }
    ExReleaseFastMutex(&DmapLock);

    WdfRequestComplete(Request, Status);
}

static VOID
NTAPI
DmapEvtFileCleanup(
    _In_ WDFFILEOBJECT FileObject)
{
    PDMAP_DEVICE Context = DmapGetDevice(WdfFileObjectGetDevice(FileObject));
    PDMAP_FILE File = DmapGetFile(FileObject);
    PDMAP_MAPPING Mapping;

    PAGED_CODE();

    ExAcquireFastMutex(&DmapLock);
    Mapping = File->Mapping;
    File->Mapping = NULL;
    if (Mapping != NULL)
    {
        DmapUnmapLocked(Mapping);
        RemoveEntryList(&Mapping->Link);
    }
    if (File->Opened)
    {
        ASSERT(File->Bar < DMAP_MAX_BARS);
        ASSERT(Context->Opens != 0);
        IoRemoveShareAccess(WdfFileObjectWdmGetFileObject(FileObject), &Context->Bars[File->Bar].Share);
        File->Opened = FALSE;
        Context->Opens--;
    }
    ExReleaseFastMutex(&DmapLock);

    if (Mapping != NULL)
    {
        ObDereferenceObject(Mapping->Process);
        ExFreePoolWithTag(Mapping, DMAP_TAG);
    }
}

static NTSTATUS
DmapMapMemory(
    _In_ PDMAP_DEVICE Context,
    _In_ WDFREQUEST Request,
    _Out_ PULONG_PTR Information)
{
    PDMAP_FILE File = DmapGetFile(WdfRequestGetFileObject(Request));
    BOOLEAN Is32 = WdfRequestIsFrom32BitProcess(Request);
    size_t OutputSize = Is32 ? sizeof(DMAP_MAPMEMORY_OUTPUT_BUFFER32) : sizeof(DMAP_MAPMEMORY_OUTPUT_BUFFER);
    PDMAP_MAPPING Mapping = NULL;
    PVOID Output;
    PVOID UserVa = NULL;
    ULONG Length = 0;
    NTSTATUS Status;

    *Information = 0;
    if (WdfRequestGetRequestorMode(Request) != UserMode)
        return STATUS_INVALID_DEVICE_REQUEST;

    Status = WdfRequestRetrieveOutputBuffer(Request, OutputSize, &Output, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    ExAcquireFastMutex(&DmapLock);
    if (!File->Opened || File->Bar >= Context->BarCount || Context->Bars[File->Bar].Mdl == NULL)
    {
        Status = STATUS_DEVICE_REMOVED;
    }
    else if (File->Mapping != NULL)
    {
        if (File->Mapping->Process != PsGetCurrentProcess())
            Status = STATUS_ACCESS_DENIED;
        else if (File->Mapping->UserVa == NULL)
            Status = STATUS_DEVICE_REMOVED;
        else
            UserVa = File->Mapping->UserVa;
        Length = Context->Bars[File->Bar].Length;
    }
    else
    {
        PDMAP_BAR Bar = &Context->Bars[File->Bar];

        Mapping = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Mapping), DMAP_TAG);
        if (Mapping == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            _SEH2_TRY
            {
                UserVa = MmMapLockedPagesSpecifyCache(Bar->Mdl, UserMode, MmNonCached, NULL, FALSE,
                                                      NormalPagePriority | MdlMappingNoExecute);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                UserVa = NULL;
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;

            if (UserVa == NULL)
            {
                if (NT_SUCCESS(Status))
                    Status = STATUS_INSUFFICIENT_RESOURCES;
            }
            else if (Is32 && !DmapFits32((ULONG64)(ULONG_PTR)UserVa, Bar->Length))
            {
                MmUnmapLockedPages(UserVa, Bar->Mdl);
                UserVa = NULL;
                Status = STATUS_CONFLICTING_ADDRESSES;
            }
            else
            {
                Mapping->Owner = Context;
                Mapping->Bar = File->Bar;
                Mapping->Process = PsGetCurrentProcess();
                Mapping->ProcessId = PsGetCurrentProcessId();
                Mapping->UserVa = UserVa;
                ObReferenceObject(Mapping->Process);
                InsertTailList(&DmapMappings, &Mapping->Link);
                Context->Mappings++;
                File->Mapping = Mapping;
                Length = Bar->Length;
                DPRINT1("DMap: mapped BAR %lu (%I64x, %lx bytes) at %p in process %p\n",
                        File->Bar, Bar->Physical.QuadPart, Bar->Length, UserVa, Mapping->ProcessId);
                Mapping = NULL;
            }
        }
    }
    ExReleaseFastMutex(&DmapLock);

    if (Mapping != NULL)
        ExFreePoolWithTag(Mapping, DMAP_TAG);
    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(UserVa != NULL && Length != 0);
    if (Is32)
    {
        PDMAP_MAPMEMORY_OUTPUT_BUFFER32 Result = Output;

        Result->Address = (ULONG)(ULONG_PTR)UserVa;
        Result->Length = Length;
    }
    else
    {
        PDMAP_MAPMEMORY_OUTPUT_BUFFER Result = Output;

        Result->Address = UserVa;
        Result->Length = Length;
    }
    *Information = OutputSize;
    return STATUS_SUCCESS;
}

static VOID
NTAPI
DmapEvtIoInCallerContext(
    _In_ WDFDEVICE Device,
    _In_ WDFREQUEST Request)
{
    WDF_REQUEST_PARAMETERS Parameters;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    WDF_REQUEST_PARAMETERS_INIT(&Parameters);
    WdfRequestGetParameters(Request, &Parameters);

    if (Parameters.Type != WdfRequestTypeDeviceControl)
    {
        Status = WdfDeviceEnqueueRequest(Device, Request);
        if (!NT_SUCCESS(Status))
            WdfRequestComplete(Request, Status);
        return;
    }

    switch (Parameters.Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_DMAP_MAPMEMORY:
            Status = DmapMapMemory(DmapGetDevice(Device), Request, &Information);
            break;
        case IOCTL_DMAP_READPORT:
        case IOCTL_DMAP_WRITEPORT:
            Status = STATUS_NOT_SUPPORTED;
            break;
        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }
    WdfRequestCompleteWithInformation(Request, Status, Information);
}

static VOID
NTAPI
DmapEvtIoDefault(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request)
{
    UNREFERENCED_PARAMETER(Queue);
    WdfRequestComplete(Request, STATUS_INVALID_DEVICE_REQUEST);
}

static NTSTATUS
DmapCreateAlias(
    _In_ WDFDEVICE Device)
{
    WCHAR Alias[DMAP_ALIAS_CHARS];
    WDFMEMORY HardwareIds;
    UNICODE_STRING Link;
    ULONG Address = 0;
    ULONG Length;
    NTSTATUS Status;

    Status = WdfDeviceQueryProperty(Device, DevicePropertyAddress, sizeof(Address), &Address, &Length);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WdfDeviceAllocAndQueryProperty(Device, DevicePropertyHardwareID, PagedPool,
                                            WDF_NO_OBJECT_ATTRIBUTES, &HardwareIds);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!DmapBuildAlias(WdfMemoryGetBuffer(HardwareIds, NULL), Address, Alias, ARRAYSIZE(Alias)))
    {
        WdfObjectDelete(HardwareIds);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    WdfObjectDelete(HardwareIds);

    RtlInitUnicodeString(&Link, Alias);
    Status = WdfDeviceCreateSymbolicLink(Device, &Link);
    if (NT_SUCCESS(Status))
        DPRINT1("DMap: alias %wZ\n", &Link);
    return Status;
}

static NTSTATUS
NTAPI
DmapEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS PnpPower;
    WDF_FILEOBJECT_CONFIG FileConfig;
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_OBJECT_ATTRIBUTES FileAttributes;
    WDF_IO_QUEUE_CONFIG QueueConfig;
    DECLARE_UNICODE_STRING_SIZE(DeviceName, 32);
    UNICODE_STRING Reference;
    PDMAP_DEVICE Context;
    WDFDEVICE Device;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Driver);
    PAGED_CODE();

    Status = RtlUnicodeStringPrintf(&DeviceName, L"\\Device\\DMap%ld", InterlockedIncrement(&DmapDeviceCount) - 1);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WdfDeviceInitAssignName(DeviceInit, &DeviceName);
    if (!NT_SUCCESS(Status))
        return Status;

    WdfDeviceInitSetDeviceType(DeviceInit, FILE_DEVICE_DMAP);
    WdfDeviceInitSetCharacteristics(DeviceInit, FILE_DEVICE_SECURE_OPEN, TRUE);
    WdfDeviceInitSetIoInCallerContextCallback(DeviceInit, DmapEvtIoInCallerContext);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&PnpPower);
    PnpPower.EvtDevicePrepareHardware = DmapEvtPrepareHardware;
    PnpPower.EvtDeviceReleaseHardware = DmapEvtReleaseHardware;
    PnpPower.EvtDeviceQueryRemove = DmapEvtQueryRemove;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &PnpPower);

    WDF_FILEOBJECT_CONFIG_INIT(&FileConfig, DmapEvtFileCreate, NULL, DmapEvtFileCleanup);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&FileAttributes, DMAP_FILE);
    WdfDeviceInitSetFileObjectConfig(DeviceInit, &FileConfig, &FileAttributes);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, DMAP_DEVICE);
    Status = WdfDeviceCreate(&DeviceInit, &Attributes, &Device);
    if (!NT_SUCCESS(Status))
        return Status;

    Context = DmapGetDevice(Device);
    RtlZeroMemory(Context, sizeof(*Context));
    Context->Device = Device;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&QueueConfig, WdfIoQueueDispatchParallel);
    QueueConfig.EvtIoDefault = DmapEvtIoDefault;
    Status = WdfIoQueueCreate(Device, &QueueConfig, WDF_NO_OBJECT_ATTRIBUTES, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlInitUnicodeString(&Reference, L"0");
    Status = WdfDeviceCreateDeviceInterface(Device, &GUID_DEVINTERFACE_DMap, &Reference);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Reference, L"1");
    Status = WdfDeviceCreateDeviceInterface(Device, &GUID_DEVINTERFACE_DMap, &Reference);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = DmapCreateAlias(Device);
    if (!NT_SUCCESS(Status))
        DPRINT1("DMap: no compatibility alias, status %08lx\n", Status);
    return STATUS_SUCCESS;
}

static VOID
NTAPI
DmapEvtDriverUnload(
    _In_ WDFDRIVER Driver)
{
    UNREFERENCED_PARAMETER(Driver);

    if (DmapNotifyRegistered)
    {
        PsSetCreateProcessNotifyRoutine(DmapProcessNotify, TRUE);
        DmapNotifyRegistered = FALSE;
    }
    ASSERT(IsListEmpty(&DmapMappings));
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG Config;
    WDFDRIVER Driver;
    NTSTATUS Status;

    ExInitializeFastMutex(&DmapLock);
    InitializeListHead(&DmapMappings);

    WDF_DRIVER_CONFIG_INIT(&Config, DmapEvtDeviceAdd);
    Config.DriverPoolTag = DMAP_TAG;
    Config.EvtDriverUnload = DmapEvtDriverUnload;
    Status = WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &Config, &Driver);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = PsSetCreateProcessNotifyRoutine(DmapProcessNotify, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    DmapNotifyRegistered = TRUE;
    return STATUS_SUCCESS;
}
