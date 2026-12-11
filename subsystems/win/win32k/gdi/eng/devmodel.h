/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display driver model policy for graphics devices
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

static inline
BOOLEAN
EngpOpensThroughWddmHandOver(
    _In_ BOOLEAN HandOverActive,
    _In_ BOOLEAN DeviceIsWddm)
{
    return HandOverActive && DeviceIsWddm;
}

static inline
ULONG
EngpPrimaryRank(
    _In_ BOOLEAN HasVgaDriver,
    _In_ BOOLEAN DeviceIsWddm,
    _In_ BOOLEAN Attached)
{
    if (HasVgaDriver)
        return 0;
    return (DeviceIsWddm ? 1 : 3) + (Attached ? 1 : 0);
}

static inline
BOOLEAN
EngpCountsAsXddmDisplay(
    _In_ BOOLEAN HasDeviceObject,
    _In_ BOOLEAN DeviceIsWddm,
    _In_ BOOLEAN HasVgaDriver,
    _In_ BOOLEAN Mirroring)
{
    return HasDeviceObject && !DeviceIsWddm && !HasVgaDriver && !Mirroring;
}

static inline
BOOLEAN
EngpMayAttachToDesktop(
    _In_ BOOLEAN Primary,
    _In_ BOOLEAN DeviceIsWddm,
    _In_ BOOLEAN XddmDisplayPresent,
    _In_ BOOLEAN AttachSetting)
{
    if (Primary)
        return TRUE;
    if (DeviceIsWddm && XddmDisplayPresent)
        return FALSE;
    return AttachSetting;
}

static inline
BOOLEAN
EngpKeepsGraphicsDevice(
    _In_ BOOLEAN Primary,
    _In_ BOOLEAN DeviceIsWddm,
    _In_ BOOLEAN XddmDisplayPresent)
{
    return Primary || !DeviceIsWddm || !XddmDisplayPresent;
}

static inline
BOOLEAN
EngpCompositionSupported(
    _In_ BOOLEAN HasPrimary,
    _In_ BOOLEAN PrimaryHasDeviceObject,
    _In_ BOOLEAN PrimaryIsWddm)
{
    return !HasPrimary || !PrimaryHasDeviceObject || PrimaryIsWddm;
}
