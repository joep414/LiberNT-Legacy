/*
 * PROJECT:     LiberNT headers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Offering a stretch to the display driver, for callers with a scaler of their own
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define DRIVER_STRETCH_ROUTINE       0xfffe0027

#define DRIVER_STRETCH_REFUSED       0
#define DRIVER_STRETCH_DRAWN         1
#define DRIVER_STRETCH_DRAWN_BY_CPU  2

typedef struct _DRIVER_STRETCH
{
    HDC hdcTarget;
    HDC hdcSource;
    LONG xTarget;
    LONG yTarget;
    LONG cxTarget;
    LONG cyTarget;
    LONG xSource;
    LONG ySource;
    LONG cxSource;
    LONG cySource;
    BOOL Blend;
} DRIVER_STRETCH, *PDRIVER_STRETCH;
