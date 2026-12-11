/*
 * PROJECT:     LiberNT VideoPort
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tracks whether the miniport found the adapter of a VideoPort device
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

typedef enum _VP_ADAPTER_STATE
{
    VpAdapterAdded = 0,
    VpAdapterStarted,
    VpAdapterRemoved
} VP_ADAPTER_STATE;

static inline
VP_ADAPTER_STATE
VpAdapterStateAfterFindAdapter(
    _In_ VP_ADAPTER_STATE State,
    _In_ BOOLEAN Found)
{
    if (State == VpAdapterAdded && Found)
        return VpAdapterStarted;
    return State;
}

static inline
BOOLEAN
VpAdapterMayOpen(
    _In_ VP_ADAPTER_STATE State)
{
    return State == VpAdapterStarted;
}

static inline
BOOLEAN
VpAdapterRemoveDeletesDevice(
    _In_ VP_ADAPTER_STATE State)
{
    return State == VpAdapterAdded;
}

static inline
BOOLEAN
VpAdapterPublishesDisplayInterface(
    _In_ VP_ADAPTER_STATE State)
{
    return State == VpAdapterStarted;
}
