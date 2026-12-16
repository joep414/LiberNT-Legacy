/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Paths handed to display drivers through DrvStrokePath and DrvFillPath
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define ENGP_MAX_PATH_COORDINATE ((1 << 25) - 1)

typedef enum _ENGP_DRIVER_DRAW
{
    EngpDriverDrawNotHandled,
    EngpDriverDrawDone,
    EngpDriverDrawFailed
} ENGP_DRIVER_DRAW;

typedef struct _ENGPATH
{
    EPATHOBJ epo;
    PATH path;
    PVOID pvBuffer;
} ENGPATH, *PENGPATH;

FORCEINLINE
ENGP_DRIVER_DRAW
EngpClassifyDriverDraw(
    _In_ BOOL bResult)
{
    if (bResult == FALSE)
        return EngpDriverDrawNotHandled;
    if ((ULONG)bResult == DDI_ERROR)
        return EngpDriverDrawFailed;
    return EngpDriverDrawDone;
}

FORCEINLINE
BOOLEAN
EngpCapsAllowFill(
    _In_ FLONG flGraphicsCaps,
    _In_ FLONG flOptions,
    _In_ BOOLEAN bBeziers)
{
    if (bBeziers && !(flGraphicsCaps & GCAPS_BEZIERS))
        return FALSE;
    if (flOptions & FP_WINDINGMODE)
        return (flGraphicsCaps & GCAPS_WINDINGFILL) != 0;
    return (flGraphicsCaps & GCAPS_ALTERNATEFILL) != 0;
}

BOOL
NTAPI
ENGPATH_bInit(
    _Out_ PENGPATH pep,
    _In_reads_(cpt) const POINT *ppt,
    _In_reads_opt_(cpt) const BYTE *pjTypes,
    _In_ ULONG cpt,
    _In_opt_ const POINTL *pptlOffset,
    _In_ BOOLEAN bClose,
    _In_ BOOLEAN bIntegers);

VOID
NTAPI
ENGPATH_vCleanup(
    _Inout_ PENGPATH pep);

BOOLEAN
NTAPI
EngpDriverFillsPaths(
    _In_ SURFOBJ *pso,
    _In_ FLONG flOptions,
    _In_ BOOLEAN bBeziers);

ENGP_DRIVER_DRAW
NTAPI
EngpDriverFillPath(
    _Inout_ SURFOBJ *pso,
    _In_ PENGPATH pep,
    _In_opt_ CLIPOBJ *pco,
    _In_ BRUSHOBJ *pbo,
    _In_ POINTL *pptlBrushOrg,
    _In_ MIX mix,
    _In_ FLONG flOptions);

ENGP_DRIVER_DRAW
NTAPI
EngpDriverStrokeLines(
    _Inout_ SURFOBJ *pso,
    _In_opt_ CLIPOBJ *pco,
    _In_ BRUSHOBJ *pbo,
    _In_reads_(cpt) const POINT *ppt,
    _In_ ULONG cpt,
    _In_ MIX mix,
    _In_ BOOLEAN bIntegers);
