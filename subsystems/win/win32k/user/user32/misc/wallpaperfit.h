/*
 * PROJECT:     LiberNT user32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Size a wallpaper for the monitors that show it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

BOOL
UserFitWallpaper(
    _In_ BOOL Tile,
    _In_ UINT Style,
    _In_ SIZE Image,
    _In_reads_(Count) const SIZE *Monitors,
    _In_ UINT Count,
    _Out_ PRECT Source,
    _Out_ PSIZE Target);
