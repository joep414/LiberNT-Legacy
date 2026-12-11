/*
 * PROJECT:     LiberNT VideoPort
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Chooses where VideoPortGetRomImage reads an adapter's ROM from
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#pragma once

typedef enum _VP_ROM_SOURCE
{
    VpRomNone = 0,
    VpRomFromPci,
    VpRomFromShadow
} VP_ROM_SOURCE;

static inline
VP_ROM_SOURCE
VpRomSourceAfter(
    _In_ VP_ROM_SOURCE Previous,
    _In_ BOOLEAN IsPci,
    _In_ BOOLEAN ShadowMapped)
{
    if (Previous == VpRomNone && IsPci)
        return VpRomFromPci;

    if (Previous != VpRomFromShadow && ShadowMapped)
        return VpRomFromShadow;

    return VpRomNone;
}
