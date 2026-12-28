/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Recognizes fixed legacy ranges that bridge windows do not bound
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

#define IOP_LEGACY_MEMORY_FIRST 0xA0000ULL
#define IOP_LEGACY_MEMORY_LAST  0xFFFFFULL
#define IOP_LEGACY_PORT_LAST    0x3FFULL

static inline
BOOLEAN
IopIsFixedLegacyRequirement(
    _In_ UCHAR Type,
    _In_ ULONGLONG Minimum,
    _In_ ULONGLONG Maximum,
    _In_ ULONG Length)
{
    if (Length == 0 || Maximum < Minimum || Maximum - Minimum != (ULONGLONG)Length - 1)
        return FALSE;

    switch (Type)
    {
        case CmResourceTypeMemory:
            return Minimum >= IOP_LEGACY_MEMORY_FIRST && Maximum <= IOP_LEGACY_MEMORY_LAST;

        case CmResourceTypePort:
            return Maximum <= IOP_LEGACY_PORT_LAST;

        default:
            return FALSE;
    }
}

typedef enum _IOP_CANDIDATE_KIND
{
    IopCandidateOrdinary = 0,
    IopCandidateBootSetting,
    IopCandidateOverlappingBootSetting,
    IopCandidateFixedLegacy
} IOP_CANDIDATE_KIND;

typedef enum _IOP_CLAIM_KIND
{
    IopClaimAssigned = 0,
    IopClaimBootSetting,
    IopClaimHalReport
} IOP_CLAIM_KIND;

static inline
BOOLEAN
IopResDbClaimBlocks(
    _In_ IOP_CANDIDATE_KIND Candidate,
    _In_ IOP_CLAIM_KIND Claim)
{
    switch (Candidate)
    {
        case IopCandidateBootSetting:
            return Claim != IopClaimHalReport;

        case IopCandidateOverlappingBootSetting:
            return Claim == IopClaimAssigned;

        case IopCandidateFixedLegacy:
            return Claim != IopClaimBootSetting;

        default:
            return TRUE;
    }
}
