/*
 * PROJECT:     LiberNT VideoPort
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decides whether VideoPort connects a miniport interrupt
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

typedef struct _VP_INTERRUPT_REPORT
{
    BOOLEAN Present;
    ULONG Level;
    ULONG Vector;
} VP_INTERRUPT_REPORT, *PVP_INTERRUPT_REPORT;

static inline
BOOLEAN
VpShouldConnectInterrupt(
    _In_ BOOLEAN HasIsr,
    _In_ const VP_INTERRUPT_REPORT *BeforeFind,
    _In_ const VP_INTERRUPT_REPORT *AfterFind)
{
    if (!HasIsr)
        return FALSE;

    if (AfterFind->Level != 0 || AfterFind->Vector != 0)
        return TRUE;

    /* An interrupt assigned with a zero level and vector cannot be cleared by the miniport */
    return BeforeFind->Present && AfterFind->Present &&
           BeforeFind->Level == 0 && BeforeFind->Vector == 0;
}
