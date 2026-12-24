/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Layer names of the functions that the i386 HAL has twice
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

/*
 * The i386 HAL holds an APIC and a PIC interrupt layer, and an ACPI and a
 * legacy platform layer. Each layer is a component that is compiled with its
 * own definition, which gives its copy of a shared function a name of its own:
 * KfLowerIrql becomes ApicKfLowerIrql or PicKfLowerIrql. Calls inside a layer
 * reach that layer directly. Everything else is compiled without a definition
 * and reaches generic/halselect.c, which has the plain names and calls the
 * layer that suits the machine.
 */

#if defined(HALP_APIC_LAYER)
#define HALP_INTERRUPT_LAYER(Name) Apic##Name
#elif defined(HALP_PIC_LAYER)
#define HALP_INTERRUPT_LAYER(Name) Pic##Name
#endif

#ifdef HALP_INTERRUPT_LAYER
#define HalBeginSystemInterrupt             HALP_INTERRUPT_LAYER(HalBeginSystemInterrupt)
#define HalCalibratePerformanceCounter      HALP_INTERRUPT_LAYER(HalCalibratePerformanceCounter)
#define HalClearSoftwareInterrupt           HALP_INTERRUPT_LAYER(HalClearSoftwareInterrupt)
#define HalDisableSystemInterrupt           HALP_INTERRUPT_LAYER(HalDisableSystemInterrupt)
#define HalEnableSystemInterrupt            HALP_INTERRUPT_LAYER(HalEnableSystemInterrupt)
#define HalEndSystemInterrupt               HALP_INTERRUPT_LAYER(HalEndSystemInterrupt)
#define HalRequestSoftwareInterrupt         HALP_INTERRUPT_LAYER(HalRequestSoftwareInterrupt)
#define HalSetProfileInterval               HALP_INTERRUPT_LAYER(HalSetProfileInterval)
#define HalSetTimeIncrement                 HALP_INTERRUPT_LAYER(HalSetTimeIncrement)
#define HalStartProfileInterrupt            HALP_INTERRUPT_LAYER(HalStartProfileInterrupt)
#define HalStopProfileInterrupt             HALP_INTERRUPT_LAYER(HalStopProfileInterrupt)
#define HalpCalibrateStallExecution         HALP_INTERRUPT_LAYER(HalpCalibrateStallExecution)
#define HalpGetRootInterruptVector          HALP_INTERRUPT_LAYER(HalpGetRootInterruptVector)
#define HalpInitPhase0                      HALP_INTERRUPT_LAYER(HalpInitPhase0)
#define HalpInitPhase1                      HALP_INTERRUPT_LAYER(HalpInitPhase1)
#define HalpInitProcessor                   HALP_INTERRUPT_LAYER(HalpInitProcessor)
#define HalpInitializeClock                 HALP_INTERRUPT_LAYER(HalpInitializeClock)
#define HalpInitializePICs                  HALP_INTERRUPT_LAYER(HalpInitializePICs)
#define HalpQueryProfileSourceInformation   HALP_INTERRUPT_LAYER(HalpQueryProfileSourceInformation)
#define HalpRestoreClock                    HALP_INTERRUPT_LAYER(HalpRestoreClock)
#define HalpRestoreInterruptControllers     HALP_INTERRUPT_LAYER(HalpRestoreInterruptControllers)
#define HalpRestoreLocalInterrupts          HALP_INTERRUPT_LAYER(HalpRestoreLocalInterrupts)
#define HalpSaveInterruptControllers        HALP_INTERRUPT_LAYER(HalpSaveInterruptControllers)
#define HalpSaveLocalInterrupts             HALP_INTERRUPT_LAYER(HalpSaveLocalInterrupts)
#define HalpSecondaryQueryInformation       HALP_INTERRUPT_LAYER(HalpSecondaryQueryInformation)
#define HalpSecondaryRegisterInterface      HALP_INTERRUPT_LAYER(HalpSecondaryRegisterInterface)
#define HalpVectorToIrql                    HALP_INTERRUPT_LAYER(HalpVectorToIrql)
#define KeQueryPerformanceCounter           HALP_INTERRUPT_LAYER(KeQueryPerformanceCounter)
#define KeStallExecutionProcessor           HALP_INTERRUPT_LAYER(KeStallExecutionProcessor)
#define KfLowerIrql                         HALP_INTERRUPT_LAYER(KfLowerIrql)
#endif

/* Only the layers themselves use these, so one of the two can keep the name */
#ifdef HALP_PIC_LAYER
#define HalpApcInterrupt                    PicHalpApcInterrupt
#define HalpApcInterruptHandler             PicHalpApcInterruptHandler
#define HalpClockInterrupt                  PicHalpClockInterrupt
#define HalpClockInterruptHandler           PicHalpClockInterruptHandler
#define HalpDispatchInterrupt               PicHalpDispatchInterrupt
#define HalpIrqToVector                     PicHalpIrqToVector
#define HalpProfileInterrupt                PicHalpProfileInterrupt
#define HalpProfileInterruptHandler         PicHalpProfileInterruptHandler
#define HalpVectorToIrq                     PicHalpVectorToIrq
#endif

#if defined(HALP_ACPI_LAYER)
#define HALP_PLATFORM_LAYER(Name) Acpi##Name
#elif defined(HALP_LEGACY_LAYER)
#define HALP_PLATFORM_LAYER(Name) Legacy##Name
#endif

#ifdef HALP_PLATFORM_LAYER
#define HalAdjustResourceList               HALP_PLATFORM_LAYER(HalAdjustResourceList)
#define HalAssignSlotResources              HALP_PLATFORM_LAYER(HalAssignSlotResources)
#define HalGetBusData                       HALP_PLATFORM_LAYER(HalGetBusData)
#define HalGetBusDataByOffset               HALP_PLATFORM_LAYER(HalGetBusDataByOffset)
#define HalGetInterruptVector               HALP_PLATFORM_LAYER(HalGetInterruptVector)
#define HalReportResourceUsage              HALP_PLATFORM_LAYER(HalReportResourceUsage)
#define HalSetBusData                       HALP_PLATFORM_LAYER(HalSetBusData)
#define HalSetBusDataByOffset               HALP_PLATFORM_LAYER(HalSetBusDataByOffset)
#define HalTranslateBusAddress              HALP_PLATFORM_LAYER(HalTranslateBusAddress)
#define HaliInitPnpDriver                   HALP_PLATFORM_LAYER(HaliInitPnpDriver)
#define HalpAssignSlotResources             HALP_PLATFORM_LAYER(HalpAssignSlotResources)
#define HalpInitBusHandlers                 HALP_PLATFORM_LAYER(HalpInitBusHandlers)
#define HalpInitializePciBus                HALP_PLATFORM_LAYER(HalpInitializePciBus)
#define HalpIs16BitPortDecodeSupported      HALP_PLATFORM_LAYER(HalpIs16BitPortDecodeSupported)
#define HalpSetupAcpiPhase0                 HALP_PLATFORM_LAYER(HalpSetupAcpiPhase0)
#endif
