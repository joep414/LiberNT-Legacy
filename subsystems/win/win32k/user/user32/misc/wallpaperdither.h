/*
 * PROJECT:     LiberNT user32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reduce a wallpaper to the colors of a palette screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

BOOL
UserDitherWallpaper(
    _In_reads_bytes_(Height * Stride) const BYTE *Source,
    _In_ LONG Stride,
    _In_ LONG Width,
    _In_ LONG Height,
    _In_reads_(256) const PALETTEENTRY *Palette,
    _Out_writes_bytes_(Height * TargetStride) BYTE *Target,
    _In_ LONG TargetStride);
