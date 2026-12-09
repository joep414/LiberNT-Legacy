/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decides whether an Intel processor has the Pentium LOCK CMPXCHG8B errata
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

static inline
BOOLEAN
KiIsPentiumLockErrataPresent(
    _In_ ULONG CpuType,
    _In_ ULONG CpuStep)
{
    /* Quark reports family 5, model 9 and does not have the errata */
    return (CpuType == 5) && ((CpuStep >> 8) < 9);
}
