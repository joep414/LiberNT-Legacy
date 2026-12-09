/*
 * PROJECT:     LiberNT Hardware Abstraction Layer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether the local APIC is still sending the last interprocessor interrupt
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

#define APIC_ICR0_DELIVERY_STATUS 0x00001000UL

static inline
BOOLEAN
HalpApicIcrBusy(
    _In_ ULONG IcrLow,
    _In_ BOOLEAN SelfIpiStaysPending)
{
    if (SelfIpiStaysPending)
        return FALSE;

    return (IcrLow & APIC_ICR0_DELIVERY_STATUS) != 0;
}
