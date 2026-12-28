/*
 * PROJECT:     LiberNT user32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Size a wallpaper for the monitors that show it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#define NDEBUG
#include <libernt/debug.h>
#include "wallpaperfit.h"

#define WALLPAPER_STYLE_STRETCH 2
#define WALLPAPER_STYLE_FIT     6
#define WALLPAPER_STYLE_FILL    10

static
LONG
UserScale(
    _In_ LONG Value,
    _In_ LONG Numerator,
    _In_ LONG Denominator)
{
    return (LONG)(((LONGLONG)Value * Numerator + Denominator / 2) / Denominator);
}

BOOL
UserFitWallpaper(
    _In_ BOOL Tile,
    _In_ UINT Style,
    _In_ SIZE Image,
    _In_reads_(Count) const SIZE *Monitors,
    _In_ UINT Count,
    _Out_ PRECT Source,
    _Out_ PSIZE Target)
{
    SIZE Size, Largest = { 0, 0 };
    BOOL ByWidth;
    UINT i;

    ASSERT(Image.cx > 0 && Image.cy > 0);
    Source->left = Source->top = 0;
    Source->right = Image.cx;
    Source->bottom = Image.cy;
    *Target = Image;

    if (Tile || Count == 0 ||
        (Style != WALLPAPER_STYLE_STRETCH && Style != WALLPAPER_STYLE_FIT && Style != WALLPAPER_STYLE_FILL))
    {
        return FALSE;
    }

    for (i = 0; i < Count; i++)
    {
        Size = Monitors[i];
        if (Size.cx <= 0 || Size.cy <= 0)
            return FALSE;
        if (Style != WALLPAPER_STYLE_STRETCH)
        {
            ByWidth = (LONGLONG)Size.cx * Image.cy > (LONGLONG)Size.cy * Image.cx;
            if (Style == WALLPAPER_STYLE_FIT)
                ByWidth = !ByWidth;
            if (ByWidth)
                Size.cy = UserScale(Image.cy, Size.cx, Image.cx);
            else
                Size.cx = UserScale(Image.cx, Size.cy, Image.cy);
        }
        Largest.cx = max(Largest.cx, max(Size.cx, 1));
        Largest.cy = max(Largest.cy, max(Size.cy, 1));
    }

    if (Largest.cx > Image.cx || Largest.cy > Image.cy)
        return FALSE;

    if (Style == WALLPAPER_STYLE_FILL && Count == 1)
    {
        Size.cx = min(Image.cx, UserScale(Monitors[0].cx, Image.cx, Largest.cx));
        Size.cy = min(Image.cy, UserScale(Monitors[0].cy, Image.cy, Largest.cy));
        Source->left = (Image.cx - Size.cx) / 2;
        Source->top = (Image.cy - Size.cy) / 2;
        Source->right = Source->left + Size.cx;
        Source->bottom = Source->top + Size.cy;
        Largest = Monitors[0];
    }

    if (Largest.cx == Image.cx && Largest.cy == Image.cy)
        return FALSE;
    *Target = Largest;
    return TRUE;
}
