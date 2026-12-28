/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Areas of device surfaces that are known to have one color, so that they need not be read back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

extern INT gcountPWO;

VOID
SOLID_vForgetAll(VOID);

VOID
SOLID_vCleanup(
    _Inout_ PSURFACE psurf);

VOID
SOLID_vForget(
    _Inout_ PSURFACE psurf,
    _In_ const RECTL *prcl);

VOID
SOLID_vFill(
    _Inout_ PSURFACE psurf,
    _In_opt_ CLIPOBJ *pco,
    _In_ const RECTL *prcl,
    _In_ ULONG iColor);

BOOL
SOLID_bFillKnown(
    _In_ PSURFACE psurf,
    _In_opt_ CLIPOBJ *pco,
    _In_ const RECTL *prcl,
    _Inout_ SURFOBJ *psoBitmap,
    _Out_ RECTL *prclUnknown);
