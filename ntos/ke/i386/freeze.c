/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Processor freeze support for i386
 * COPYRIGHT:
 */

/* INCLUDES *******************************************************************/

#include <ntoskrnl.h>
#include "freezeowner.h"
#define NDEBUG
#include <debug.h>

static PVOID volatile KiFreezeOwner;

VOID
NTAPI
KxFreezeExecution(
    VOID)
{
    PKPRCB Prcb = KeGetCurrentPrcb();
    KAFFINITY Targets;

    ASSERT((__readeflags() & EFLAGS_INTERRUPT_MASK) == 0);

    while (!KiTryAcquireFreezeOwner(Prcb, &Prcb->IpiFrozen, &KiFreezeOwner))
        YieldProcessor();

    Targets = KiFreezeTargets(KeActiveProcessors.Bitmap[0], Prcb->SetMember);
    /* TODO: send IPI_FREEZE to Targets and wait for them once i386 starts other processors */
    ASSERT(Targets == 0);
}

VOID
NTAPI
KxThawExecution(
    VOID)
{
    PKPRCB Prcb = KeGetCurrentPrcb();

    ASSERT((__readeflags() & EFLAGS_INTERRUPT_MASK) == 0);

    KiReleaseFreezeOwner(Prcb, &Prcb->IpiFrozen, &KiFreezeOwner);
}

BOOLEAN
NTAPI
KxIsFreezeOwner(
    _In_ PKPRCB Prcb)
{
    return KiFreezeOwner == (PVOID)Prcb;
}

KCONTINUE_STATUS
NTAPI
KxSwitchKdProcessor(
    _In_ ULONG ProcessorIndex)
{
    PKPRCB Prcb = KeGetCurrentPrcb();

    return KiSwitchFreezeOwner(Prcb, &Prcb->IpiFrozen, KiFreezeOwner, Prcb->Number, ProcessorIndex);
}
