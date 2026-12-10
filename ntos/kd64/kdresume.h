/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where a served debug service request resumes
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

static inline
ULONG_PTR
KdpServiceResumePc(
    _In_ ULONG_PTR ReportedPc,
    _In_ ULONG_PTR CurrentPc,
    _In_ ULONG BreakpointSize)
{
    if (CurrentPc != ReportedPc)
        return CurrentPc;

    return ReportedPc + BreakpointSize;
}
