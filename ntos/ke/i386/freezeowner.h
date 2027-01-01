/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Debugger freeze ownership and target set for i386
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

static inline
BOOLEAN
KiTryAcquireFreezeOwner(
    _In_ PVOID Prcb,
    _Inout_ volatile ULONG *IpiFrozen,
    _Inout_ PVOID volatile *Owner)
{
    PVOID Previous;

    ASSERT(Prcb != NULL);

    Previous = InterlockedCompareExchangePointer(Owner, Prcb, NULL);
    if (Previous == Prcb)
    {
        ASSERT(*IpiFrozen == (IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE));
        return TRUE;
    }

    if (Previous != NULL)
        return FALSE;

    ASSERT(*IpiFrozen == IPI_FROZEN_STATE_RUNNING);
    *IpiFrozen = IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE;
    return TRUE;
}

static inline
VOID
KiReleaseFreezeOwner(
    _In_ PVOID Prcb,
    _Inout_ volatile ULONG *IpiFrozen,
    _Inout_ PVOID volatile *Owner)
{
    ASSERT(Prcb != NULL);
    ASSERT(*Owner == Prcb);
    ASSERT(*IpiFrozen == (IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE));

    *IpiFrozen = IPI_FROZEN_STATE_RUNNING;
    InterlockedExchangePointer(Owner, NULL);
}

static inline
KAFFINITY
KiFreezeTargets(
    _In_ KAFFINITY Active,
    _In_ KAFFINITY Self)
{
    ASSERT(Self != 0);
    ASSERT((Self & (Self - 1)) == 0);

    return Active & ~Self;
}
