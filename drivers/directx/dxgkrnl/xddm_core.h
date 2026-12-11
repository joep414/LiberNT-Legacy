/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decisions for the software fallback adapters while an XDDM display exists
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

typedef enum _DXGK_XDDM_FALLBACK_ACTION
{
    DxgkXddmFallbackKeep = 0,
    DxgkXddmFallbackRetire,
    DxgkXddmFallbackRestore
} DXGK_XDDM_FALLBACK_ACTION;

FORCEINLINE
BOOLEAN
DxgkXddmIsFallback(
    _In_ BOOLEAN IsBasicDisplayFallback,
    _In_ BOOLEAN IsBasicRenderAdapter)
{
    return IsBasicDisplayFallback || IsBasicRenderAdapter;
}

FORCEINLINE
BOOLEAN
DxgkXddmFallbackYieldsAtStart(
    _In_ BOOLEAN IsFallback,
    _In_ BOOLEAN XddmPresent)
{
    return IsFallback && XddmPresent;
}

FORCEINLINE
BOOLEAN
DxgkXddmPresenceChanged(
    _In_ ULONG PreviousCount,
    _In_ ULONG Count)
{
    return (PreviousCount == 0) != (Count == 0);
}

FORCEINLINE
DXGK_XDDM_FALLBACK_ACTION
DxgkXddmFallbackAction(
    _In_ BOOLEAN IsFallback,
    _In_ BOOLEAN XddmPresent,
    _In_ BOOLEAN Started,
    _In_ BOOLEAN Retired)
{
    if (!IsFallback)
        return DxgkXddmFallbackKeep;
    if (XddmPresent)
        return Started ? DxgkXddmFallbackRetire : DxgkXddmFallbackKeep;
    return (Retired && !Started) ? DxgkXddmFallbackRestore : DxgkXddmFallbackKeep;
}
