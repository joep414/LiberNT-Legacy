/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Areas of device surfaces that are known to have one color, so that they need not be read back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "ddobj.h"

#define NDEBUG
#include <debug.h>

#define SOLID_AREAS 32
#define SOLID_PIECES 16

typedef struct _SOLID_AREA
{
    RECTL rcl;
    ULONG iColor;
} SOLID_AREA, *PSOLID_AREA;

typedef struct _SOLID_LIST
{
    LONG lGeneration;
    ULONG cAreas;
    SOLID_AREA aAreas[SOLID_AREAS];
} SOLID_LIST;

static LONG glSolidGeneration;

static BOOL
SOLID_bCanKnow(
    _In_ PSURFACE psurf)
{
    PPDEVOBJ ppdev = (PPDEVOBJ)psurf->SurfObj.hdev;

    return psurf->SurfObj.iType != STYPE_BITMAP &&
           psurf->SurfObj.iBitmapFormat >= BMF_16BPP &&
           psurf->SurfObj.iBitmapFormat <= BMF_32BPP &&
           !(psurf->flags & REDIRECTION_SURFACE) &&
           ppdev != NULL &&
           !(ppdev->flFlags & PDEV_META_DEVICE) &&
           (ppdev->pDirectDraw == NULL || ppdev->pDirectDraw->cUsers == 0) &&
           gcountPWO == 0;
}

static ULONG
SOLID_cCut(
    _In_ const RECTL *prcl,
    _In_ const RECTL *prclHole,
    _Out_writes_(4) RECTL *prclPieces)
{
    RECTL rclHole;
    ULONG c = 0;

    if (!RECTL_bIntersectRect(&rclHole, prcl, prclHole))
    {
        prclPieces[0] = *prcl;
        return 1;
    }

    if (rclHole.top > prcl->top)
        RECTL_vSetRect(&prclPieces[c++], prcl->left, prcl->top, prcl->right, rclHole.top);
    if (rclHole.bottom < prcl->bottom)
        RECTL_vSetRect(&prclPieces[c++], prcl->left, rclHole.bottom, prcl->right, prcl->bottom);
    if (rclHole.left > prcl->left)
        RECTL_vSetRect(&prclPieces[c++], prcl->left, rclHole.top, rclHole.left, rclHole.bottom);
    if (rclHole.right < prcl->right)
        RECTL_vSetRect(&prclPieces[c++], rclHole.right, rclHole.top, prcl->right, rclHole.bottom);
    return c;
}

static ULONGLONG
SOLID_ullSize(
    _In_ const RECTL *prcl)
{
    return (ULONGLONG)(ULONG)(prcl->right - prcl->left) * (ULONG)(prcl->bottom - prcl->top);
}

static VOID
SOLID_vInsert(
    _Inout_ PSOLID_LIST pList,
    _In_ const RECTL *prcl,
    _In_ ULONG iColor)
{
    ULONG i, iSmallest = 0;

    if (pList->cAreas < SOLID_AREAS)
    {
        iSmallest = pList->cAreas++;
    }
    else
    {
        for (i = 1; i < SOLID_AREAS; i++)
        {
            if (SOLID_ullSize(&pList->aAreas[i].rcl) < SOLID_ullSize(&pList->aAreas[iSmallest].rcl))
                iSmallest = i;
        }
        if (SOLID_ullSize(&pList->aAreas[iSmallest].rcl) >= SOLID_ullSize(prcl))
            return;
    }

    pList->aAreas[iSmallest].rcl = *prcl;
    pList->aAreas[iSmallest].iColor = iColor;
}

VOID
SOLID_vForgetAll(VOID)
{
    InterlockedIncrement(&glSolidGeneration);
}

VOID
SOLID_vForgetSurface(
    _Inout_ PSURFACE psurf)
{
    ASSERT(psurf->pSolid != NULL);
    psurf->pSolid->cAreas = 0;
}

VOID
SOLID_vCleanup(
    _Inout_ PSURFACE psurf)
{
    if (psurf->pSolid != NULL)
    {
        ExFreePoolWithTag(psurf->pSolid, GDITAG_SOLID_AREAS);
        psurf->pSolid = NULL;
    }
}

VOID
SOLID_vForget(
    _Inout_ PSURFACE psurf,
    _In_ const RECTL *prcl)
{
    PSOLID_LIST pList = psurf->pSolid;
    SOLID_AREA Cut[SOLID_AREAS];
    RECTL arclPieces[4], rcl;
    ULONG i, j, cCut = 0, cKept = 0, cPieces;

    if (pList == NULL || pList->cAreas == 0)
        return;

    for (i = 0; i < pList->cAreas; i++)
    {
        if (RECTL_bIntersectRect(&rcl, &pList->aAreas[i].rcl, prcl))
            Cut[cCut++] = pList->aAreas[i];
        else
            pList->aAreas[cKept++] = pList->aAreas[i];
    }
    pList->cAreas = cKept;

    for (i = 0; i < cCut; i++)
    {
        cPieces = SOLID_cCut(&Cut[i].rcl, prcl, arclPieces);
        for (j = 0; j < cPieces; j++)
            SOLID_vInsert(pList, &arclPieces[j], Cut[i].iColor);
    }
}

VOID
SOLID_vFill(
    _Inout_ PSURFACE psurf,
    _In_opt_ CLIPOBJ *pco,
    _In_ const RECTL *prcl,
    _In_ ULONG iColor)
{
    PSOLID_LIST pList;
    RECT_ENUM RectEnum;
    RECTL rcl, rclPart;
    BOOL bMore;
    ULONG i;

    if (!SOLID_bCanKnow(psurf))
    {
        if (psurf->pSolid != NULL)
            SOLID_vForgetSurface(psurf);
        return;
    }

    if (psurf->pSolid == NULL)
    {
        psurf->pSolid = ExAllocatePoolWithTag(PagedPool, sizeof(SOLID_LIST), GDITAG_SOLID_AREAS);
        if (psurf->pSolid == NULL)
            return;
        psurf->pSolid->cAreas = 0;
    }

    pList = psurf->pSolid;
    if (pList->cAreas == 0 || pList->lGeneration != glSolidGeneration)
    {
        pList->cAreas = 0;
        pList->lGeneration = glSolidGeneration;
    }

    if (!RECTL_bClipRectBySize(&rcl, prcl, &psurf->SurfObj.sizlBitmap))
        return;

    if (pco == NULL || pco->iDComplexity == DC_TRIVIAL)
    {
        SOLID_vForget(psurf, &rcl);
        SOLID_vInsert(pList, &rcl, iColor);
        return;
    }

    if (!RECTL_bIntersectRect(&rcl, &rcl, &pco->rclBounds))
        return;

    SOLID_vForget(psurf, &rcl);
    if (pco->iDComplexity != DC_COMPLEX)
    {
        SOLID_vInsert(pList, &rcl, iColor);
        return;
    }

    CLIPOBJ_cEnumStart(pco, FALSE, CT_RECTANGLES, CD_ANY, 0);
    do
    {
        bMore = CLIPOBJ_bEnum(pco, sizeof(RectEnum), (PVOID)&RectEnum);
        for (i = 0; i < RectEnum.c; i++)
        {
            if (RECTL_bIntersectRect(&rclPart, &rcl, &RectEnum.arcl[i]))
                SOLID_vInsert(pList, &rclPart, iColor);
        }
    }
    while (bMore);
}

static ULONG
SOLID_cVisible(
    _In_opt_ CLIPOBJ *pco,
    _In_ const RECTL *prcl,
    _Out_writes_(SOLID_PIECES) RECTL *prclVisible)
{
    RECT_ENUM RectEnum;
    ULONG i, c = 0;
    BOOL bMore;

    prclVisible[0] = *prcl;
    if (pco == NULL || pco->iDComplexity == DC_TRIVIAL)
        return 1;
    if (!RECTL_bIntersectRect(&prclVisible[0], prcl, &pco->rclBounds))
        return 0;
    if (pco->iDComplexity != DC_COMPLEX)
        return 1;

    CLIPOBJ_cEnumStart(pco, FALSE, CT_RECTANGLES, CD_ANY, 0);
    do
    {
        bMore = CLIPOBJ_bEnum(pco, sizeof(RectEnum), (PVOID)&RectEnum);
        for (i = 0; i < RectEnum.c; i++)
        {
            if (c == SOLID_PIECES)
            {
                prclVisible[0] = *prcl;
                return 1;
            }
            if (RECTL_bIntersectRect(&prclVisible[c], prcl, &RectEnum.arcl[i]))
                c++;
        }
    }
    while (bMore);
    return c;
}

BOOL
SOLID_bFillKnown(
    _In_ PSURFACE psurf,
    _In_opt_ CLIPOBJ *pco,
    _In_ const RECTL *prcl,
    _Inout_ SURFOBJ *psoBitmap,
    _Out_ RECTL *prclUnknown)
{
    PSOLID_LIST pList = psurf->pSolid;
    RECTL arclRest[SOLID_PIECES], arclNext[SOLID_PIECES], arclPieces[4], rclPart;
    ULONG i, j, k, cRest, cNext, cPieces;

    *prclUnknown = *prcl;
    if (pList == NULL || pList->cAreas == 0 || pList->lGeneration != glSolidGeneration || !SOLID_bCanKnow(psurf))
        return FALSE;

    cRest = SOLID_cVisible(pco, prcl, arclRest);
    for (i = 0; i < pList->cAreas && cRest != 0; i++)
    {
        if (!RECTL_bIntersectRect(&rclPart, &pList->aAreas[i].rcl, prcl))
            continue;

        cNext = 0;
        for (j = 0; j < cRest; j++)
        {
            cPieces = SOLID_cCut(&arclRest[j], &pList->aAreas[i].rcl, arclPieces);
            if (cNext + cPieces > SOLID_PIECES)
                return FALSE;
            for (k = 0; k < cPieces; k++)
                arclNext[cNext++] = arclPieces[k];
        }
        cRest = cNext;
        RtlCopyMemory(arclRest, arclNext, cRest * sizeof(RECTL));

        RECTL_vOffsetRect(&rclPart, -prcl->left, -prcl->top);
        DibFunctionsForBitmapFormat[psoBitmap->iBitmapFormat].DIB_ColorFill(psoBitmap, &rclPart, pList->aAreas[i].iColor);
    }

    if (cRest == 0)
        return TRUE;

    *prclUnknown = arclRest[0];
    for (i = 1; i < cRest; i++)
    {
        prclUnknown->left = min(prclUnknown->left, arclRest[i].left);
        prclUnknown->top = min(prclUnknown->top, arclRest[i].top);
        prclUnknown->right = max(prclUnknown->right, arclRest[i].right);
        prclUnknown->bottom = max(prclUnknown->bottom, arclRest[i].bottom);
    }
    return FALSE;
}
