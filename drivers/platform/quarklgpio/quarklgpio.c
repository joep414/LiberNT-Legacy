/*
 * PROJECT:     LiberNT Intel Quark legacy GPIO driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GpioClx client for the Intel Quark X1000 legacy bridge GPIOs
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#include <ntddk.h>
#include <wdf.h>
#include <wdmsec.h>
#include <gpioclx.h>

#define NDEBUG
#include <debug.h>

#include "quarklgpiohw.h"

#define QUARKLGPIO_TAG 'pGLQ'

typedef struct _QUARKLGPIO_WELL_STATE
{
    ULONG Enable;
    ULONG Direction;
    ULONG Level;
} QUARKLGPIO_WELL_STATE;

typedef struct _QUARKLGPIO_CONTEXT
{
    PUCHAR Port;
    ULONG Length;
    KSPIN_LOCK Lock;
    BOOLEAN Powered;
    BOOLEAN Saved;
    QUARKLGPIO_WELL_STATE SavedState[QuarkLgpioWellCount];
    UCHAR Connections[QUARKLGPIO_TOTAL_PINS];
} QUARKLGPIO_CONTEXT, *PQUARKLGPIO_CONTEXT;

static KSPIN_LOCK QuarkLgpioCompatLock;
static PQUARKLGPIO_CONTEXT QuarkLgpioCompatContext;
static WDFDEVICE QuarkLgpioControlDevice;

static
ULONG
QuarkLgpioRead(
    _In_ PQUARKLGPIO_CONTEXT Context,
    _In_ QUARKLGPIO_WELL Well,
    _In_ ULONG Register)
{
    ULONG Offset = QuarkLgpioWellBase(Well) + Register;

    ASSERT(Context->Port != NULL);
    ASSERT(Offset + sizeof(ULONG) <= Context->Length);
    return READ_PORT_ULONG((PULONG)(Context->Port + Offset));
}

static
VOID
QuarkLgpioWrite(
    _In_ PQUARKLGPIO_CONTEXT Context,
    _In_ QUARKLGPIO_WELL Well,
    _In_ ULONG Register,
    _In_ ULONG Value)
{
    ULONG Offset = QuarkLgpioWellBase(Well) + Register;

    ASSERT(Context->Port != NULL);
    ASSERT(Offset + sizeof(ULONG) <= Context->Length);
    WRITE_PORT_ULONG((PULONG)(Context->Port + Offset), Value);
}

static
VOID
QuarkLgpioModify(
    _In_ PQUARKLGPIO_CONTEXT Context,
    _In_ ULONG Register,
    _In_ ULONG64 SetMask,
    _In_ ULONG64 ClearMask)
{
    QUARKLGPIO_WELL Well;
    ULONG SetBits;
    ULONG ClearBits;
    ULONG Value;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT((SetMask & ClearMask) == 0);

    for (Well = QuarkLgpioCoreWell; Well < QuarkLgpioWellCount; Well++)
    {
        SetBits = QuarkLgpioWellBits(Well, SetMask);
        ClearBits = QuarkLgpioWellBits(Well, ClearMask);
        if ((SetBits | ClearBits) == 0)
            continue;
        Value = QuarkLgpioRead(Context, Well, Register);
        QuarkLgpioWrite(Context, Well, Register, QuarkLgpioUpdate(Well, Value, SetBits, ClearBits));
    }
}

static
NTSTATUS
QuarkLgpioPinTableMask(
    _In_ BANK_ID BankId,
    _In_reads_(PinCount) PPIN_NUMBER PinNumberTable,
    _In_ ULONG PinCount,
    _Out_ PULONG64 PinMask)
{
    ULONG Index;

    *PinMask = 0;
    if (BankId != 0 || PinNumberTable == NULL || PinCount == 0)
        return STATUS_INVALID_PARAMETER;

    for (Index = 0; Index < PinCount; Index++)
    {
        if (PinNumberTable[Index] >= QUARKLGPIO_TOTAL_PINS)
            return STATUS_INVALID_PARAMETER;
        *PinMask |= 1ULL << PinNumberTable[Index];
    }
    return STATUS_SUCCESS;
}

static
VOID
QuarkLgpioCountConnections(
    _In_ PQUARKLGPIO_CONTEXT Context,
    _In_ ULONG64 PinMask,
    _In_ BOOLEAN Connect)
{
    ULONG Pin;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(QuarkLgpioValidMask(PinMask));

    for (Pin = 0; Pin < QUARKLGPIO_TOTAL_PINS; Pin++)
    {
        if (!(PinMask & (1ULL << Pin)))
            continue;
        if (Connect)
        {
            ASSERT(Context->Connections[Pin] < MAXUCHAR);
            Context->Connections[Pin]++;
        }
        else
        {
            ASSERT(Context->Connections[Pin] != 0);
            if (Context->Connections[Pin] != 0)
                Context->Connections[Pin]--;
        }
    }
}

static
NTSTATUS
QuarkLgpioCompatExecuteLocked(
    _In_ PQUARKLGPIO_CONTEXT Context,
    _In_ QUARKLGPIO_COMPAT_OPERATION Operation,
    _In_ QUARKLGPIO_WELL Well,
    _In_ ULONG Mask,
    _Out_ PULONG Result)
{
    ULONG Registers[QUARKLGPIO_WELL_REGISTERS];
    ULONG64 PinMask;
    ULONG Dirty;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    *Result = 0;

    if (!Context->Powered || Context->Port == NULL)
        return STATUS_DEVICE_NOT_READY;
    if (!QuarkLgpioCompatReads(Operation))
    {
        if (!QuarkLgpioCompatPinMask(Well, Mask, &PinMask))
            return STATUS_INVALID_PARAMETER;
        if (QuarkLgpioCompatBusy(Context->Connections, PinMask))
            return STATUS_DEVICE_BUSY;
    }
    else
    {
        Mask = 0;
    }

    for (Index = 0; Index < QUARKLGPIO_WELL_REGISTERS; Index++)
        Registers[Index] = QuarkLgpioRead(Context, Well, Index * sizeof(ULONG));
    Dirty = QuarkLgpioCompatExecute(Operation, Well, Mask, Registers, Result);
    for (Index = 0; Index < QUARKLGPIO_WELL_REGISTERS; Index++)
    {
        if (Dirty & (1UL << Index))
            QuarkLgpioWrite(Context, Well, Index * sizeof(ULONG), Registers[Index]);
    }
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
QuarkLgpioCompatEvtIoDeviceControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode)
{
    QUARKLGPIO_COMPAT_OPERATION Operation = QuarkLgpioCompatOperation(IoControlCode);
    PQUARKLGPIO_INPUT_BUFFER Input;
    QUARKLGPIO_WELL Well;
    PULONG Output = NULL;
    ULONG Result = 0;
    ULONG Mask;
    NTSTATUS Status;
    KIRQL Irql;

    UNREFERENCED_PARAMETER(Queue);
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    if (Operation == QuarkLgpioCompatInvalid)
    {
        WdfRequestComplete(Request, STATUS_INVALID_DEVICE_REQUEST);
        return;
    }
    if (Operation == QuarkLgpioCompatUnsupported)
    {
        /* TODO: IOCTL_QUARKLGPIO_SET_DIR and IOCTL_QUARKLGPIO_WRITE_PINS, whose contract is not published */
        WdfRequestComplete(Request, STATUS_NOT_SUPPORTED);
        return;
    }

    Status = WdfRequestRetrieveInputBuffer(Request, sizeof(*Input), (PVOID *)&Input, NULL);
    if (!NT_SUCCESS(Status))
    {
        WdfRequestComplete(Request, Status);
        return;
    }
    if (!QuarkLgpioCompatWell(Input->Bank, &Well))
    {
        WdfRequestComplete(Request, STATUS_INVALID_PARAMETER);
        return;
    }
    Mask = Input->Mask;

    if (QuarkLgpioCompatReads(Operation))
    {
        Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(*Output), (PVOID *)&Output, NULL);
        if (!NT_SUCCESS(Status))
        {
            WdfRequestComplete(Request, Status);
            return;
        }
    }

    KeAcquireSpinLock(&QuarkLgpioCompatLock, &Irql);
    if (QuarkLgpioCompatContext == NULL)
    {
        Status = STATUS_DEVICE_NOT_READY;
    }
    else
    {
        KeAcquireSpinLockAtDpcLevel(&QuarkLgpioCompatContext->Lock);
        Status = QuarkLgpioCompatExecuteLocked(QuarkLgpioCompatContext, Operation, Well, Mask, &Result);
        KeReleaseSpinLockFromDpcLevel(&QuarkLgpioCompatContext->Lock);
    }
    KeReleaseSpinLock(&QuarkLgpioCompatLock, Irql);

    if (NT_SUCCESS(Status) && Output != NULL)
    {
        *Output = Result;
        WdfRequestCompleteWithInformation(Request, Status, sizeof(*Output));
        return;
    }
    WdfRequestComplete(Request, Status);
}

static
VOID
QuarkLgpioCompatCreate(
    _In_ PQUARKLGPIO_CONTEXT Context)
{
    DECLARE_CONST_UNICODE_STRING(Name, QUARKLGPIO_COMPAT_NAME);
    DECLARE_CONST_UNICODE_STRING(Alias, QUARKLGPIO_COMPAT_ALIAS);
    WDF_IO_QUEUE_CONFIG QueueConfig;
    PWDFDEVICE_INIT Init;
    WDFDEVICE Device;
    NTSTATUS Status;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Context->Port != NULL);

    if (QuarkLgpioControlDevice != NULL)
    {
        DPRINT1("QUARKLGPIO: another controller already owns the compatibility interface\n");
        return;
    }

    Init = WdfControlDeviceInitAllocate(WdfGetDriver(), &SDDL_DEVOBJ_SYS_ALL_ADM_ALL);
    if (Init == NULL)
    {
        DPRINT1("QUARKLGPIO: cannot allocate the compatibility device\n");
        return;
    }
    WdfDeviceInitSetDeviceType(Init, FILE_DEVICE_QUARKLGPIO);
    WdfDeviceInitSetCharacteristics(Init, FILE_DEVICE_SECURE_OPEN, TRUE);
    Status = WdfDeviceInitAssignName(Init, &Name);
    if (!NT_SUCCESS(Status))
    {
        WdfDeviceInitFree(Init);
        DPRINT1("QUARKLGPIO: cannot name the compatibility device: %lx\n", Status);
        return;
    }
    Status = WdfDeviceCreate(&Init, WDF_NO_OBJECT_ATTRIBUTES, &Device);
    if (!NT_SUCCESS(Status))
    {
        WdfDeviceInitFree(Init);
        DPRINT1("QUARKLGPIO: cannot create the compatibility device: %lx\n", Status);
        return;
    }

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&QueueConfig, WdfIoQueueDispatchParallel);
    QueueConfig.PowerManaged = WdfFalse;
    QueueConfig.EvtIoDeviceControl = QuarkLgpioCompatEvtIoDeviceControl;
    Status = WdfIoQueueCreate(Device, &QueueConfig, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
    if (NT_SUCCESS(Status))
        Status = WdfDeviceCreateSymbolicLink(Device, &Alias);
    if (!NT_SUCCESS(Status))
    {
        WdfObjectDelete(Device);
        DPRINT1("QUARKLGPIO: cannot publish the compatibility interface: %lx\n", Status);
        return;
    }

    KeAcquireSpinLock(&QuarkLgpioCompatLock, &Irql);
    ASSERT(QuarkLgpioCompatContext == NULL);
    QuarkLgpioCompatContext = Context;
    KeReleaseSpinLock(&QuarkLgpioCompatLock, Irql);
    QuarkLgpioControlDevice = Device;
    WdfControlFinishInitializing(Device);
}

static
VOID
QuarkLgpioCompatDelete(
    _In_ PQUARKLGPIO_CONTEXT Context)
{
    WDFDEVICE Device;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeAcquireSpinLock(&QuarkLgpioCompatLock, &Irql);
    if (QuarkLgpioCompatContext != Context)
    {
        KeReleaseSpinLock(&QuarkLgpioCompatLock, Irql);
        return;
    }
    QuarkLgpioCompatContext = NULL;
    KeReleaseSpinLock(&QuarkLgpioCompatLock, Irql);

    Device = QuarkLgpioControlDevice;
    ASSERT(Device != NULL);
    QuarkLgpioControlDevice = NULL;
    WdfObjectDelete(Device);
}

static
NTSTATUS
NTAPI
QuarkLgpioPrepareController(
    _In_ WDFDEVICE Device,
    _In_ PVOID ContextPointer,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PQUARKLGPIO_CONTEXT Context = ContextPointer;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource;
    ULONG Index;

    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(ResourcesRaw);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    RtlZeroMemory(Context, sizeof(*Context));
    KeInitializeSpinLock(&Context->Lock);

    for (Index = 0; Index < WdfCmResourceListGetCount(ResourcesTranslated); Index++)
    {
        Resource = WdfCmResourceListGetDescriptor(ResourcesTranslated, Index);
        if (Resource == NULL || Resource->Type != CmResourceTypePort)
            continue;
        if (!(Resource->Flags & CM_RESOURCE_PORT_IO) ||
            Resource->u.Port.Length < QUARKLGPIO_REGISTER_SPAN ||
            Resource->u.Port.Start.HighPart != 0 ||
            Resource->u.Port.Start.LowPart > MAXUSHORT)
        {
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        }

        Context->Port = (PUCHAR)(ULONG_PTR)Resource->u.Port.Start.LowPart;
        Context->Length = Resource->u.Port.Length;
        DPRINT1("QUARKLGPIO: controller at I/O port %lx\n", Resource->u.Port.Start.LowPart);
        QuarkLgpioCompatCreate(Context);
        return STATUS_SUCCESS;
    }
    return STATUS_DEVICE_CONFIGURATION_ERROR;
}

static
NTSTATUS
NTAPI
QuarkLgpioReleaseController(
    _In_ WDFDEVICE Device,
    _In_ PVOID ContextPointer)
{
    PQUARKLGPIO_CONTEXT Context = ContextPointer;

    UNREFERENCED_PARAMETER(Device);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    QuarkLgpioCompatDelete(Context);
    Context->Powered = FALSE;
    Context->Port = NULL;
    Context->Length = 0;
    Context->Saved = FALSE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
QuarkLgpioStartController(
    _In_ PVOID ContextPointer,
    _In_ BOOLEAN RestoreContext,
    _In_ WDF_POWER_DEVICE_STATE PreviousPowerState)
{
    PQUARKLGPIO_CONTEXT Context = ContextPointer;
    QUARKLGPIO_WELL Well;
    KIRQL Irql;

    UNREFERENCED_PARAMETER(PreviousPowerState);
    ASSERT(Context->Port != NULL);

    KeAcquireSpinLock(&Context->Lock, &Irql);
    ASSERT(!Context->Powered);
    if (RestoreContext && Context->Saved)
    {
        for (Well = QuarkLgpioCoreWell; Well < QuarkLgpioWellCount; Well++)
        {
            QuarkLgpioWrite(Context, Well, QUARKLGPIO_WELL_LEVEL, Context->SavedState[Well].Level);
            QuarkLgpioWrite(Context, Well, QUARKLGPIO_WELL_DIRECTION, Context->SavedState[Well].Direction);
            QuarkLgpioWrite(Context, Well, QUARKLGPIO_WELL_ENABLE, Context->SavedState[Well].Enable);
        }
        Context->Saved = FALSE;
    }
    Context->Powered = TRUE;
    KeReleaseSpinLock(&Context->Lock, Irql);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
QuarkLgpioStopController(
    _In_ PVOID ContextPointer,
    _In_ BOOLEAN SaveContext,
    _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PQUARKLGPIO_CONTEXT Context = ContextPointer;
    QUARKLGPIO_WELL Well;
    ULONG Valid;
    KIRQL Irql;

    UNREFERENCED_PARAMETER(TargetState);
    ASSERT(Context->Port != NULL);

    KeAcquireSpinLock(&Context->Lock, &Irql);
    ASSERT(Context->Powered);
    Context->Powered = FALSE;
    if (!SaveContext)
    {
        KeReleaseSpinLock(&Context->Lock, Irql);
        return STATUS_SUCCESS;
    }
    for (Well = QuarkLgpioCoreWell; Well < QuarkLgpioWellCount; Well++)
    {
        Valid = Well == QuarkLgpioCoreWell ? QUARKLGPIO_CORE_BITS : QUARKLGPIO_RESUME_BITS;
        Context->SavedState[Well].Enable = QuarkLgpioRead(Context, Well, QUARKLGPIO_WELL_ENABLE) & Valid;
        Context->SavedState[Well].Direction = QuarkLgpioRead(Context, Well, QUARKLGPIO_WELL_DIRECTION) & Valid;
        Context->SavedState[Well].Level = QuarkLgpioRead(Context, Well, QUARKLGPIO_WELL_LEVEL) & Valid;
    }
    Context->Saved = TRUE;
    KeReleaseSpinLock(&Context->Lock, Irql);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
QuarkLgpioQueryControllerBasicInformation(
    _In_ PVOID ContextPointer,
    _Out_ PCLIENT_CONTROLLER_BASIC_INFORMATION Information)
{
    UNREFERENCED_PARAMETER(ContextPointer);

    RtlZeroMemory(Information, sizeof(*Information));
    Information->Version = GPIO_CONTROLLER_BASIC_INFORMATION_VERSION;
    Information->Size = sizeof(*Information);
    Information->TotalPins = QUARKLGPIO_TOTAL_PINS;
    Information->NumberOfPinsPerBank = QUARKLGPIO_TOTAL_PINS;
    Information->Flags.MemoryMappedController = FALSE;
    Information->Flags.FormatIoRequestsAsMasks = TRUE;
    Information->Flags.IndependentIoHwSupported = FALSE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
QuarkLgpioConnectIoPins(
    _In_ PVOID ContextPointer,
    _In_ PGPIO_CONNECT_IO_PINS_PARAMETERS Parameters)
{
    PQUARKLGPIO_CONTEXT Context = ContextPointer;
    ULONG64 PinMask;
    NTSTATUS Status;
    KIRQL Irql;

    if (Parameters->ConnectMode != ConnectModeInput && Parameters->ConnectMode != ConnectModeOutput)
        return STATUS_INVALID_PARAMETER;
    Status = QuarkLgpioPinTableMask(Parameters->BankId, Parameters->PinNumberTable, Parameters->PinCount, &PinMask);
    if (!NT_SUCCESS(Status))
        return Status;

    /* FIXME: the legacy GPIOs have no programmable bias, so PullConfiguration is ignored */
    KeAcquireSpinLock(&Context->Lock, &Irql);
    QuarkLgpioModify(Context, QUARKLGPIO_WELL_ENABLE, PinMask, 0);
    if (Parameters->ConnectMode == ConnectModeInput)
        QuarkLgpioModify(Context, QUARKLGPIO_WELL_DIRECTION, PinMask, 0);
    else
        QuarkLgpioModify(Context, QUARKLGPIO_WELL_DIRECTION, 0, PinMask);
    QuarkLgpioCountConnections(Context, PinMask, TRUE);
    KeReleaseSpinLock(&Context->Lock, Irql);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
QuarkLgpioDisconnectIoPins(
    _In_ PVOID ContextPointer,
    _In_ PGPIO_DISCONNECT_IO_PINS_PARAMETERS Parameters)
{
    PQUARKLGPIO_CONTEXT Context = ContextPointer;
    ULONG64 PinMask;
    NTSTATUS Status;
    KIRQL Irql;

    Status = QuarkLgpioPinTableMask(Parameters->BankId, Parameters->PinNumberTable, Parameters->PinCount, &PinMask);
    if (!NT_SUCCESS(Status))
        return Status;

    KeAcquireSpinLock(&Context->Lock, &Irql);
    if (!Parameters->DisconnectFlags.PreserveConfiguration && Parameters->DisconnectMode == ConnectModeOutput)
        QuarkLgpioModify(Context, QUARKLGPIO_WELL_DIRECTION, PinMask, 0);
    QuarkLgpioCountConnections(Context, PinMask, FALSE);
    KeReleaseSpinLock(&Context->Lock, Irql);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
QuarkLgpioReadPins(
    _In_ PVOID ContextPointer,
    _In_ PGPIO_READ_PINS_MASK_PARAMETERS Parameters)
{
    PQUARKLGPIO_CONTEXT Context = ContextPointer;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Parameters->BankId != 0 || Parameters->PinValues == NULL)
        return STATUS_INVALID_PARAMETER;

    *Parameters->PinValues = QuarkLgpioPinMask(QuarkLgpioRead(Context, QuarkLgpioCoreWell, QUARKLGPIO_WELL_LEVEL),
                                               QuarkLgpioRead(Context, QuarkLgpioResumeWell, QUARKLGPIO_WELL_LEVEL));
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
QuarkLgpioWritePins(
    _In_ PVOID ContextPointer,
    _In_ PGPIO_WRITE_PINS_MASK_PARAMETERS Parameters)
{
    PQUARKLGPIO_CONTEXT Context = ContextPointer;
    KIRQL Irql;

    if (Parameters->BankId != 0 ||
        !QuarkLgpioValidMask(Parameters->SetMask) ||
        !QuarkLgpioValidMask(Parameters->ClearMask) ||
        (Parameters->SetMask & Parameters->ClearMask) != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    KeAcquireSpinLock(&Context->Lock, &Irql);
    QuarkLgpioModify(Context, QUARKLGPIO_WELL_LEVEL, Parameters->SetMask, Parameters->ClearMask);
    KeReleaseSpinLock(&Context->Lock, Irql);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
QuarkLgpioEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDFDEVICE Device;
    NTSTATUS Status;

    Status = GPIO_CLX_ProcessAddDevicePreDeviceCreate(Driver, DeviceInit, &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WdfDeviceCreate(&DeviceInit, &Attributes, &Device);
    if (!NT_SUCCESS(Status))
        return Status;
    return GPIO_CLX_ProcessAddDevicePostDeviceCreate(Driver, Device);
}

static
VOID
NTAPI
QuarkLgpioEvtDriverUnload(
    _In_ WDFDRIVER Driver)
{
    ASSERT(QuarkLgpioCompatContext == NULL);
    ASSERT(QuarkLgpioControlDevice == NULL);
    GPIO_CLX_UnregisterClient(Driver);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    GPIO_CLIENT_REGISTRATION_PACKET Packet;
    WDF_DRIVER_CONFIG Config;
    WDFDRIVER Driver;
    NTSTATUS Status;

    KeInitializeSpinLock(&QuarkLgpioCompatLock);
    WDF_DRIVER_CONFIG_INIT(&Config, QuarkLgpioEvtDeviceAdd);
    Config.DriverPoolTag = QUARKLGPIO_TAG;
    Config.EvtDriverUnload = QuarkLgpioEvtDriverUnload;
    Status = WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &Config, &Driver);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Version = GPIO_CLIENT_VERSION;
    Packet.Size = sizeof(Packet);
    Packet.Flags = GPIO_CLIENT_REGISTRATION_FLAGS_NONE;
    Packet.ControllerContextSize = sizeof(QUARKLGPIO_CONTEXT);
    Packet.CLIENT_PrepareController = QuarkLgpioPrepareController;
    Packet.CLIENT_ReleaseController = QuarkLgpioReleaseController;
    Packet.CLIENT_StartController = QuarkLgpioStartController;
    Packet.CLIENT_StopController = QuarkLgpioStopController;
    Packet.CLIENT_QueryControllerBasicInformation = QuarkLgpioQueryControllerBasicInformation;
    /* TODO: GPIO interrupts, which the legacy bridge delivers only through the GPIO status bit of the ACPI GPE0 block */
    Packet.CLIENT_ConnectIoPins = QuarkLgpioConnectIoPins;
    Packet.CLIENT_DisconnectIoPins = QuarkLgpioDisconnectIoPins;
    Packet.CLIENT_ReadGpioPinsUsingMask = QuarkLgpioReadPins;
    Packet.CLIENT_WriteGpioPinsUsingMask = QuarkLgpioWritePins;
    return GPIO_CLX_RegisterClient(Driver, &Packet, RegistryPath);
}
