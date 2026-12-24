/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Choice between the APIC and the PIC, and between ACPI and legacy, on i386
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

/* INCLUDES *******************************************************************/

#include <hal.h>
#include <libernt/hal/acpi_pci.h>

#define NDEBUG
#include <debug.h>

#define HALP_CPUID_LOCAL_APIC   0x200
#define HALP_MADT_ENTRIES       44
#define HALP_MADT_IO_APIC       1

/* No header declares this one */
VOID
NTAPI
HalCalibratePerformanceCounter(
    _In_ volatile PLONG Count,
    _In_ ULONGLONG NewCount);

/* Both layers have the function, with the type of the plain name */
#define HALP_INTERRUPT_LAYERS(Name) extern __typeof__(Name) Apic##Name, Pic##Name
#define HALP_PLATFORM_LAYERS(Name)  extern __typeof__(Name) Acpi##Name, Legacy##Name

HALP_INTERRUPT_LAYERS(HalBeginSystemInterrupt);
HALP_INTERRUPT_LAYERS(HalCalibratePerformanceCounter);
HALP_INTERRUPT_LAYERS(HalClearSoftwareInterrupt);
HALP_INTERRUPT_LAYERS(HalDisableSystemInterrupt);
HALP_INTERRUPT_LAYERS(HalEnableSystemInterrupt);
HALP_INTERRUPT_LAYERS(HalEndSystemInterrupt);
HALP_INTERRUPT_LAYERS(HalRequestSoftwareInterrupt);
HALP_INTERRUPT_LAYERS(HalSetProfileInterval);
HALP_INTERRUPT_LAYERS(HalSetTimeIncrement);
HALP_INTERRUPT_LAYERS(HalStartProfileInterrupt);
HALP_INTERRUPT_LAYERS(HalStopProfileInterrupt);
HALP_INTERRUPT_LAYERS(HalpCalibrateStallExecution);
HALP_INTERRUPT_LAYERS(HalpGetRootInterruptVector);
HALP_INTERRUPT_LAYERS(HalpInitPhase0);
HALP_INTERRUPT_LAYERS(HalpInitPhase1);
HALP_INTERRUPT_LAYERS(HalpInitProcessor);
HALP_INTERRUPT_LAYERS(HalpInitializeClock);
HALP_INTERRUPT_LAYERS(HalpInitializePICs);
HALP_INTERRUPT_LAYERS(HalpQueryProfileSourceInformation);
HALP_INTERRUPT_LAYERS(HalpRestoreClock);
HALP_INTERRUPT_LAYERS(HalpRestoreInterruptControllers);
HALP_INTERRUPT_LAYERS(HalpRestoreLocalInterrupts);
HALP_INTERRUPT_LAYERS(HalpSaveInterruptControllers);
HALP_INTERRUPT_LAYERS(HalpSaveLocalInterrupts);
HALP_INTERRUPT_LAYERS(HalpSecondaryQueryInformation);
HALP_INTERRUPT_LAYERS(HalpSecondaryRegisterInterface);
HALP_INTERRUPT_LAYERS(HalpVectorToIrql);
HALP_INTERRUPT_LAYERS(KeQueryPerformanceCounter);
HALP_INTERRUPT_LAYERS(KeStallExecutionProcessor);
HALP_INTERRUPT_LAYERS(KfLowerIrql);

HALP_PLATFORM_LAYERS(HalAdjustResourceList);
HALP_PLATFORM_LAYERS(HalAssignSlotResources);
HALP_PLATFORM_LAYERS(HalGetBusData);
HALP_PLATFORM_LAYERS(HalGetBusDataByOffset);
HALP_PLATFORM_LAYERS(HalGetInterruptVector);
HALP_PLATFORM_LAYERS(HalReportResourceUsage);
HALP_PLATFORM_LAYERS(HalSetBusData);
HALP_PLATFORM_LAYERS(HalSetBusDataByOffset);
HALP_PLATFORM_LAYERS(HalTranslateBusAddress);
HALP_PLATFORM_LAYERS(HaliInitPnpDriver);
HALP_PLATFORM_LAYERS(HalpInitBusHandlers);
HALP_PLATFORM_LAYERS(HalpIs16BitPortDecodeSupported);
extern __typeof__(HalpSetupAcpiPhase0) AcpiHalpSetupAcpiPhase0;

/* GLOBALS ********************************************************************/

extern BOOLEAN HalpOnlyBootProcessor;

/* The 8259 pair takes the interrupts, and the 8254 and the RTC keep the time */
BOOLEAN HalpPicMode;

/* There is no ACPI: buses and devices come from the firmware tree */
BOOLEAN HalpLegacyMode;

/* SELECTION ******************************************************************/

static
CODE_SEG("INIT")
BOOLEAN
HalpHasIoApic(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PDESCRIPTION_HEADER Madt;
    PUCHAR Entry, End;

    Madt = HalAcpiGetTable(LoaderBlock, APIC_SIGNATURE);
    if (Madt == NULL)
        return FALSE;

    Entry = (PUCHAR)Madt + HALP_MADT_ENTRIES;
    End = (PUCHAR)Madt + Madt->Length;
    while (Entry + 2 <= End && Entry[1] >= 2)
    {
        if (Entry[0] == HALP_MADT_IO_APIC)
            return TRUE;
        Entry += Entry[1];
    }

    return FALSE;
}

CODE_SEG("INIT")
VOID
HalpSelectLayers(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    INT CpuInfo[4];

    __cpuid(CpuInfo, 1);

    if (HalAcpiGetTable(LoaderBlock, FADT_SIGNATURE) == NULL)
    {
        HalpLegacyMode = TRUE;
        HalpPicMode = TRUE;
        HalDisableFirmwareMapper = FALSE;
        HalHardwareIdString = L"e_isa_up";
        HalName = L"PC Compatible Eisa/Isa HAL";
    }
    else if (!(CpuInfo[3] & HALP_CPUID_LOCAL_APIC) || !HalpHasIoApic(LoaderBlock))
    {
        HalpPicMode = TRUE;
        HalHardwareIdString = L"acpipic_up";
    }

    /* Other processors start through the local APIC */
    if (HalpPicMode)
        HalpOnlyBootProcessor = TRUE;
}

BOOLEAN
NTAPI
HalpIsPicMode(VOID)
{
    return HalpPicMode;
}

/* INTERRUPT LAYER ************************************************************/

VOID
FASTCALL
KfLowerIrql(
    _In_ KIRQL NewIrql)
{
    if (HalpPicMode)
        PicKfLowerIrql(NewIrql);
    else
        ApicKfLowerIrql(NewIrql);
}

VOID
FASTCALL
HalRequestSoftwareInterrupt(
    _In_ KIRQL Irql)
{
    if (HalpPicMode)
        PicHalRequestSoftwareInterrupt(Irql);
    else
        ApicHalRequestSoftwareInterrupt(Irql);
}

VOID
FASTCALL
HalClearSoftwareInterrupt(
    _In_ KIRQL Irql)
{
    if (HalpPicMode)
        PicHalClearSoftwareInterrupt(Irql);
    else
        ApicHalClearSoftwareInterrupt(Irql);
}

BOOLEAN
NTAPI
HalBeginSystemInterrupt(
    _In_ KIRQL Irql,
    _In_ ULONG Vector,
    _Out_ PKIRQL OldIrql)
{
    if (HalpPicMode)
        return PicHalBeginSystemInterrupt(Irql, Vector, OldIrql);
    return ApicHalBeginSystemInterrupt(Irql, Vector, OldIrql);
}

/* The PIC layer may continue with a pending interrupt on the trap frame and not come back */
VOID
NTAPI
HalEndSystemInterrupt(
    _In_ KIRQL OldIrql,
    _In_ PKTRAP_FRAME TrapFrame)
{
    if (HalpPicMode)
        PicHalEndSystemInterrupt(OldIrql, TrapFrame);
    else
        ApicHalEndSystemInterrupt(OldIrql, TrapFrame);
}

BOOLEAN
NTAPI
HalEnableSystemInterrupt(
    _In_ ULONG Vector,
    _In_ KIRQL Irql,
    _In_ KINTERRUPT_MODE InterruptMode)
{
    if (HalpPicMode)
        return PicHalEnableSystemInterrupt(Vector, Irql, InterruptMode);
    return ApicHalEnableSystemInterrupt(Vector, Irql, InterruptMode);
}

VOID
NTAPI
HalDisableSystemInterrupt(
    _In_ ULONG Vector,
    _In_ KIRQL Irql)
{
    if (HalpPicMode)
        PicHalDisableSystemInterrupt(Vector, Irql);
    else
        ApicHalDisableSystemInterrupt(Vector, Irql);
}

KIRQL
FASTCALL
HalpVectorToIrql(
    _In_ UCHAR Vector)
{
    if (HalpPicMode)
        return PicHalpVectorToIrql(Vector);
    return ApicHalpVectorToIrql(Vector);
}

ULONG
NTAPI
HalpGetRootInterruptVector(
    _In_ ULONG BusInterruptLevel,
    _In_ ULONG BusInterruptVector,
    _Out_ PKIRQL Irql,
    _Out_ PKAFFINITY Affinity)
{
    if (HalpPicMode)
        return PicHalpGetRootInterruptVector(BusInterruptLevel, BusInterruptVector, Irql, Affinity);
    return ApicHalpGetRootInterruptVector(BusInterruptLevel, BusInterruptVector, Irql, Affinity);
}

NTSTATUS
HalpSecondaryQueryInformation(
    _In_ ULONG BufferSize,
    _Out_ PVOID Buffer,
    _Out_opt_ PULONG ReturnedLength)
{
    if (HalpPicMode)
        return PicHalpSecondaryQueryInformation(BufferSize, Buffer, ReturnedLength);
    return ApicHalpSecondaryQueryInformation(BufferSize, Buffer, ReturnedLength);
}

NTSTATUS
HalpSecondaryRegisterInterface(
    _In_ ULONG BufferSize,
    _In_ PVOID Buffer)
{
    if (HalpPicMode)
        return PicHalpSecondaryRegisterInterface(BufferSize, Buffer);
    return ApicHalpSecondaryRegisterInterface(BufferSize, Buffer);
}

VOID
NTAPI
HalpInitProcessor(
    _In_ ULONG ProcessorNumber,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    if (HalpPicMode)
        PicHalpInitProcessor(ProcessorNumber, LoaderBlock);
    else
        ApicHalpInitProcessor(ProcessorNumber, LoaderBlock);
}

VOID
HalpInitPhase0(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    if (HalpPicMode)
        PicHalpInitPhase0(LoaderBlock);
    else
        ApicHalpInitPhase0(LoaderBlock);
}

VOID
HalpInitPhase1(VOID)
{
    if (HalpPicMode)
        PicHalpInitPhase1();
    else
        ApicHalpInitPhase1();
}

VOID
NTAPI
HalpInitializePICs(
    _In_ BOOLEAN EnableInterrupts)
{
    if (HalpPicMode)
        PicHalpInitializePICs(EnableInterrupts);
    else
        ApicHalpInitializePICs(EnableInterrupts);
}

VOID
HalpSaveInterruptControllers(VOID)
{
    if (HalpPicMode)
        PicHalpSaveInterruptControllers();
    else
        ApicHalpSaveInterruptControllers();
}

VOID
HalpRestoreInterruptControllers(VOID)
{
    if (HalpPicMode)
        PicHalpRestoreInterruptControllers();
    else
        ApicHalpRestoreInterruptControllers();
}

ULONG
HalpSaveLocalInterrupts(VOID)
{
    if (HalpPicMode)
        return PicHalpSaveLocalInterrupts();
    return ApicHalpSaveLocalInterrupts();
}

VOID
HalpRestoreLocalInterrupts(
    _In_ ULONG Processor,
    _In_ ULONG Priority)
{
    if (HalpPicMode)
        PicHalpRestoreLocalInterrupts(Processor, Priority);
    else
        ApicHalpRestoreLocalInterrupts(Processor, Priority);
}

/* TIMERS *********************************************************************/

LARGE_INTEGER
NTAPI
KeQueryPerformanceCounter(
    _Out_opt_ PLARGE_INTEGER PerformanceFrequency)
{
    if (HalpPicMode)
        return PicKeQueryPerformanceCounter(PerformanceFrequency);
    return ApicKeQueryPerformanceCounter(PerformanceFrequency);
}

VOID
NTAPI
KeStallExecutionProcessor(
    _In_ ULONG Microseconds)
{
    if (HalpPicMode)
        PicKeStallExecutionProcessor(Microseconds);
    else
        ApicKeStallExecutionProcessor(Microseconds);
}

VOID
NTAPI
HalCalibratePerformanceCounter(
    _In_ volatile PLONG Count,
    _In_ ULONGLONG NewCount)
{
    if (HalpPicMode)
        PicHalCalibratePerformanceCounter(Count, NewCount);
    else
        ApicHalCalibratePerformanceCounter(Count, NewCount);
}

ULONG
NTAPI
HalSetTimeIncrement(
    _In_ ULONG Increment)
{
    if (HalpPicMode)
        return PicHalSetTimeIncrement(Increment);
    return ApicHalSetTimeIncrement(Increment);
}

CODE_SEG("INIT")
VOID
NTAPI
HalpCalibrateStallExecution(VOID)
{
    if (HalpPicMode)
        PicHalpCalibrateStallExecution();
    else
        ApicHalpCalibrateStallExecution();
}

CODE_SEG("INIT")
VOID
NTAPI
HalpInitializeClock(VOID)
{
    if (HalpPicMode)
        PicHalpInitializeClock();
    else
        ApicHalpInitializeClock();
}

VOID
HalpRestoreClock(VOID)
{
    if (HalpPicMode)
        PicHalpRestoreClock();
    else
        ApicHalpRestoreClock();
}

VOID
NTAPI
HalStartProfileInterrupt(
    _In_ KPROFILE_SOURCE ProfileSource)
{
    if (HalpPicMode)
        PicHalStartProfileInterrupt(ProfileSource);
    else
        ApicHalStartProfileInterrupt(ProfileSource);
}

VOID
NTAPI
HalStopProfileInterrupt(
    _In_ KPROFILE_SOURCE ProfileSource)
{
    if (HalpPicMode)
        PicHalStopProfileInterrupt(ProfileSource);
    else
        ApicHalStopProfileInterrupt(ProfileSource);
}

ULONG_PTR
NTAPI
HalSetProfileInterval(
    _In_ ULONG_PTR Interval)
{
    if (HalpPicMode)
        return PicHalSetProfileInterval(Interval);
    return ApicHalSetProfileInterval(Interval);
}

NTSTATUS
HalpQueryProfileSourceInformation(
    _In_ ULONG BufferSize,
    _Inout_ PVOID Buffer,
    _Out_opt_ PULONG ReturnedLength)
{
    if (HalpPicMode)
        return PicHalpQueryProfileSourceInformation(BufferSize, Buffer, ReturnedLength);
    return ApicHalpQueryProfileSourceInformation(BufferSize, Buffer, ReturnedLength);
}

/* PLATFORM LAYER *************************************************************/

CODE_SEG("INIT")
NTSTATUS
NTAPI
HalpSetupAcpiPhase0(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    if (HalpLegacyMode)
        return STATUS_SUCCESS;
    return AcpiHalpSetupAcpiPhase0(LoaderBlock);
}

CODE_SEG("INIT")
VOID
NTAPI
HalpInitBusHandlers(VOID)
{
    if (HalpLegacyMode)
        LegacyHalpInitBusHandlers();
    else
        AcpiHalpInitBusHandlers();
}

CODE_SEG("INIT")
ULONG
NTAPI
HalpIs16BitPortDecodeSupported(VOID)
{
    if (HalpLegacyMode)
        return LegacyHalpIs16BitPortDecodeSupported();
    return AcpiHalpIs16BitPortDecodeSupported();
}

CODE_SEG("INIT")
VOID
NTAPI
HalReportResourceUsage(VOID)
{
    if (HalpLegacyMode)
        LegacyHalReportResourceUsage();
    else
        AcpiHalReportResourceUsage();
}

NTSTATUS
NTAPI
HaliInitPnpDriver(VOID)
{
    if (HalpLegacyMode)
        return LegacyHaliInitPnpDriver();
    return AcpiHaliInitPnpDriver();
}

NTSTATUS
NTAPI
HalAdjustResourceList(
    _Inout_ PIO_RESOURCE_REQUIREMENTS_LIST *ResourceList)
{
    if (HalpLegacyMode)
        return LegacyHalAdjustResourceList(ResourceList);
    return AcpiHalAdjustResourceList(ResourceList);
}

NTSTATUS
NTAPI
HalAssignSlotResources(
    _In_ PUNICODE_STRING RegistryPath,
    _In_ PUNICODE_STRING DriverClassName,
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ INTERFACE_TYPE BusType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Inout_ PCM_RESOURCE_LIST *AllocatedResources)
{
    if (HalpLegacyMode)
    {
        return LegacyHalAssignSlotResources(RegistryPath, DriverClassName, DriverObject, DeviceObject,
                                            BusType, BusNumber, SlotNumber, AllocatedResources);
    }
    return AcpiHalAssignSlotResources(RegistryPath, DriverClassName, DriverObject, DeviceObject,
                                      BusType, BusNumber, SlotNumber, AllocatedResources);
}

ULONG
NTAPI
HalGetBusData(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    if (HalpLegacyMode)
        return LegacyHalGetBusData(BusDataType, BusNumber, SlotNumber, Buffer, Length);
    return AcpiHalGetBusData(BusDataType, BusNumber, SlotNumber, Buffer, Length);
}

ULONG
NTAPI
HalGetBusDataByOffset(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    if (HalpLegacyMode)
        return LegacyHalGetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, Offset, Length);
    return AcpiHalGetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, Offset, Length);
}

ULONG
NTAPI
HalSetBusData(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    if (HalpLegacyMode)
        return LegacyHalSetBusData(BusDataType, BusNumber, SlotNumber, Buffer, Length);
    return AcpiHalSetBusData(BusDataType, BusNumber, SlotNumber, Buffer, Length);
}

ULONG
NTAPI
HalSetBusDataByOffset(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    if (HalpLegacyMode)
        return LegacyHalSetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, Offset, Length);
    return AcpiHalSetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, Offset, Length);
}

ULONG
NTAPI
HalGetInterruptVector(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ ULONG BusInterruptLevel,
    _In_ ULONG BusInterruptVector,
    _Out_ PKIRQL Irql,
    _Out_ PKAFFINITY Affinity)
{
    if (HalpLegacyMode)
    {
        return LegacyHalGetInterruptVector(InterfaceType, BusNumber, BusInterruptLevel,
                                           BusInterruptVector, Irql, Affinity);
    }
    return AcpiHalGetInterruptVector(InterfaceType, BusNumber, BusInterruptLevel,
                                     BusInterruptVector, Irql, Affinity);
}

BOOLEAN
NTAPI
HalTranslateBusAddress(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress)
{
    if (HalpLegacyMode)
        return LegacyHalTranslateBusAddress(InterfaceType, BusNumber, BusAddress, AddressSpace, TranslatedAddress);
    return AcpiHalTranslateBusAddress(InterfaceType, BusNumber, BusAddress, AddressSpace, TranslatedAddress);
}
