/*
 * PROJECT:     LiberNT VideoPort
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Recognizes the miniport legacy ranges in an assigned resource list
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

static inline
BOOLEAN
VpIsLegacyAccessRange(
    _In_ BOOLEAN InIoSpace,
    _In_ LONGLONG Start,
    _In_ ULONG Length,
    _In_reads_(LegacyCount) const VIDEO_ACCESS_RANGE *Legacy,
    _In_ ULONG LegacyCount)
{
    ULONG Index;

    for (Index = 0; Index < LegacyCount; Index++)
    {
        if ((BOOLEAN)(Legacy[Index].RangeInIoSpace != 0) == (BOOLEAN)(InIoSpace != 0) &&
            Legacy[Index].RangeStart.QuadPart == Start &&
            Legacy[Index].RangeLength == Length)
        {
            return TRUE;
        }
    }

    return FALSE;
}
