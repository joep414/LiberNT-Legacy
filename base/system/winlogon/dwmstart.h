/*
 * PROJECT:     LiberNT Winlogon
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Desktop compositor start policy
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

static inline
BOOLEAN
WlShouldStartCompositor(
    _In_ BOOLEAN HasUser,
    _In_ BOOLEAN LiveSystem,
    _In_ BOOLEAN CompositionSupported)
{
    return (HasUser || LiveSystem) && CompositionSupported;
}
