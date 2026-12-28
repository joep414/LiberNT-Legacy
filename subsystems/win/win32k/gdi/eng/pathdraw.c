/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Path stroking and filling by display drivers and by GDI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#undef XFORMOBJ
#include "pathdraw.h"

#define NDEBUG
#include <debug.h>

#define ENGP_INITIAL_EDGES 64
#define ENGP_FIX_LIMIT ((1 << 30) - 1)

typedef BOOL (*PENGP_SEGMENT_ROUTINE)(_Inout_ PVOID pvContext, _In_ const POINTFIX *pptfxA, _In_ const POINTFIX *pptfxB);

typedef struct _ENGP_EDGE
{
    LONG yFirst;
    LONG yEnd;
    FIX fxTopX;
    FIX fxTopY;
    LONG dx;
    LONG dy;
    LONG lDirection;
} ENGP_EDGE, *PENGP_EDGE;

typedef struct _ENGP_CROSSING
{
    LONG x;
    LONG lDirection;
} ENGP_CROSSING, *PENGP_CROSSING;

typedef struct _ENGP_EDGE_LIST
{
    PENGP_EDGE pEdges;
    ULONG cEdges;
    ULONG cMax;
} ENGP_EDGE_LIST, *PENGP_EDGE_LIST;

typedef struct _ENGP_FILL
{
    SURFOBJ *pso;
    CLIPOBJ *pco;
    BRUSHOBJ *pbo;
    POINTL *pptlBrushOrg;
    ROP4 rop4;
    RECTL rclBounds;
    RECTL rclPending;
    BOOLEAN bPending;
} ENGP_FILL, *PENGP_FILL;

typedef struct _ENGP_STROKE
{
    SURFOBJ *pso;
    CLIPOBJ *pco;
    BRUSHOBJ *pbo;
    MIX mix;
} ENGP_STROKE, *PENGP_STROKE;

static
LONG
EngpFixRound(
    _In_ FIX fx)
{
    return (LONG)(((LONGLONG)fx + 8) >> 4);
}

static
LONG
EngpFixCeil(
    _In_ FIX fx)
{
    return (LONG)(((LONGLONG)fx + 15) >> 4);
}

static
LONGLONG
EngpCeilDivide(
    _In_ LONGLONG n,
    _In_ LONGLONG d)
{
    LONGLONG q = n / d;

    ASSERT(d > 0);
    return (n % d > 0) ? q + 1 : q;
}

static
LONGLONG
EngpFloorDivide(
    _In_ LONGLONG n,
    _In_ LONGLONG d)
{
    LONGLONG q = n / d;

    ASSERT(d > 0);
    return (n % d < 0) ? q - 1 : q;
}

static
BOOLEAN
EngpToFix(
    _In_ LONG l,
    _In_ LONG lOffset,
    _Out_ FIX *pfx)
{
    LONGLONG ll = (LONGLONG)l + lOffset;

    *pfx = 0;
    if (ll > ENGP_MAX_PATH_COORDINATE || ll < -ENGP_MAX_PATH_COORDINATE)
        return FALSE;
    *pfx = (FIX)(ll * 16);
    return TRUE;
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
    _In_ BOOLEAN bIntegers)
{
    PEXTPATHDATA pepd, pepdCurrent = NULL;
    PPOINTFIX pptfx, pptfxInteger;
    POINTL ptlOffset = { 0, 0 };
    ULONG i, cepd = 0, cCurves = 0;
    SIZE_T cjPoint = bIntegers ? 2 * sizeof(POINTFIX) : sizeof(POINTFIX);
    BOOLEAN bOpen = FALSE, bBeziers = FALSE;
    BYTE jType;

    ASSERT(pep != NULL);
    ASSERT(ppt != NULL);
    ASSERT(!bIntegers || pjTypes == NULL);

    RtlZeroMemory(pep, sizeof(*pep));
    if (cpt < 2 || cpt > (MAXLONG / (sizeof(EXTPATHDATA) + 2 * sizeof(POINTFIX))))
        return FALSE;
    if (pptlOffset != NULL)
        ptlOffset = *pptlOffset;

    pep->pvBuffer = ExAllocatePoolWithTag(PagedPool, cpt * (sizeof(EXTPATHDATA) + cjPoint), GDITAG_PATHOBJ);
    if (pep->pvBuffer == NULL)
        return FALSE;

    pepd = (PEXTPATHDATA)pep->pvBuffer;
    pptfx = (PPOINTFIX)&pepd[cpt];
    pptfxInteger = &pptfx[cpt];

    for (i = 0; i < cpt; i++)
    {
        if (!EngpToFix(ppt[i].x, ptlOffset.x, &pptfx[i].x) ||
            !EngpToFix(ppt[i].y, ptlOffset.y, &pptfx[i].y))
        {
            ENGPATH_vCleanup(pep);
            return FALSE;
        }
        if (bIntegers)
        {
            pptfxInteger[i].x = ppt[i].x + ptlOffset.x;
            pptfxInteger[i].y = ppt[i].y + ptlOffset.y;
        }

        if (pjTypes != NULL)
            jType = pjTypes[i];
        else
            jType = (i == 0) ? PT_MOVETO : (i == cpt - 1 && bClose) ? (PT_LINETO | PT_CLOSEFIGURE) : PT_LINETO;

        if ((jType & ~PT_CLOSEFIGURE) == PT_MOVETO)
        {
            if (bOpen)
            {
                if (pepdCurrent->pd.count > 1 || !(pepdCurrent->pd.flags & PD_BEGINSUBPATH))
                    pepdCurrent->pd.flags |= PD_ENDSUBPATH;
                else
                    cepd--;
            }
            pepdCurrent = &pepd[cepd++];
            RtlZeroMemory(pepdCurrent, sizeof(*pepdCurrent));
            pepdCurrent->pd.flags = PD_BEGINSUBPATH;
            pepdCurrent->pd.count = 1;
            pepdCurrent->pd.pptfx = &pptfx[i];
            pepdCurrent->pptfxInteger = bIntegers ? &pptfxInteger[i] : NULL;
            bOpen = TRUE;
            continue;
        }

        if (!bOpen)
        {
            ENGPATH_vCleanup(pep);
            return FALSE;
        }

        bBeziers = (jType & ~PT_CLOSEFIGURE) == PT_BEZIERTO;
        if (pepdCurrent->pd.count == 1 && (pepdCurrent->pd.flags & PD_BEGINSUBPATH))
        {
            if (bBeziers)
                pepdCurrent->pd.flags |= PD_BEZIERS;
        }
        else if (bBeziers != ((pepdCurrent->pd.flags & PD_BEZIERS) != 0))
        {
            pepdCurrent = &pepd[cepd++];
            RtlZeroMemory(pepdCurrent, sizeof(*pepdCurrent));
            pepdCurrent->pd.flags = bBeziers ? PD_BEZIERS : 0;
            pepdCurrent->pd.pptfx = &pptfx[i];
            pepdCurrent->pptfxInteger = bIntegers ? &pptfxInteger[i] : NULL;
        }
        pepdCurrent->pd.count++;
        cCurves++;
        if (bBeziers)
            pep->epo.po.fl |= PO_BEZIERS;

        if (jType & PT_CLOSEFIGURE)
        {
            pepdCurrent->pd.flags |= PD_CLOSEFIGURE | PD_ENDSUBPATH;
            bOpen = FALSE;
        }
    }

    if (bOpen)
    {
        if (pepdCurrent->pd.count > 1 || !(pepdCurrent->pd.flags & PD_BEGINSUBPATH))
            pepdCurrent->pd.flags |= PD_ENDSUBPATH;
        else
            cepd--;
    }

    if (cepd == 0 || cCurves == 0)
    {
        ENGPATH_vCleanup(pep);
        return FALSE;
    }

    ASSERT(cepd <= cpt);
    pep->epo.po.cCurves = 0;
    for (i = 0; i < cepd; i++)
    {
        ULONG c = pepd[i].pd.count - ((pepd[i].pd.flags & PD_BEGINSUBPATH) ? 1 : 0);

        if ((pepd[i].pd.flags & PD_BEZIERS) && (c % 3) != 0)
        {
            ENGPATH_vCleanup(pep);
            return FALSE;
        }
        pep->epo.po.cCurves += (pepd[i].pd.flags & PD_BEZIERS) ? c / 3 : c;
        pepd[i].ppdNext = (i + 1 < cepd) ? &pepd[i + 1] : NULL;
    }

    if (bIntegers)
        pep->epo.po.fl |= PO_ALL_INTEGERS;
    pep->epo.pPath = &pep->path;
    pep->path.epo = &pep->epo;
    pep->path.ppdFirst = pepd;
    pep->path.ppdLast = &pepd[cepd - 1];
    pep->path.ppdCurrent = pepd;
    return TRUE;
}

VOID
NTAPI
ENGPATH_vCleanup(
    _Inout_ PENGPATH pep)
{
    if (pep->pvBuffer != NULL)
        ExFreePoolWithTag(pep->pvBuffer, GDITAG_PATHOBJ);
    RtlZeroMemory(pep, sizeof(*pep));
}

static
BOOL
EngpWalkPath(
    _In_ PEPATHOBJ pepo,
    _In_ BOOLEAN bCloseAll,
    _In_ PENGP_SEGMENT_ROUTINE pfnSegment,
    _Inout_ PVOID pvContext)
{
    PEXTPATHDATA pepd;
    POINTFIX ptfxStart = { 0, 0 }, ptfxCurrent = { 0, 0 };
    POINT aptBezier[4];
    PPOINT pptFlat;
    POINTFIX ptfx;
    BOOLEAN bOpen = FALSE;
    BOOL bResult = TRUE;
    INT cFlat, j;
    ULONG i;

    C_ASSERT(sizeof(FIX) == sizeof(LONG));

    for (pepd = pepo->pPath->ppdFirst; pepd != NULL; pepd = pepd->ppdNext)
    {
        if (pepd->pd.count == 0)
            continue;

        i = 0;
        if (pepd->pd.flags & PD_BEGINSUBPATH)
        {
            if (bOpen && bCloseAll && !pfnSegment(pvContext, &ptfxCurrent, &ptfxStart))
                return FALSE;
            ptfxStart = ptfxCurrent = pepd->pd.pptfx[0];
            bOpen = TRUE;
            i = 1;
        }

        if (pepd->pd.flags & PD_BEZIERS)
        {
            for (; i + 3 <= pepd->pd.count; i += 3)
            {
                aptBezier[0].x = ptfxCurrent.x;
                aptBezier[0].y = ptfxCurrent.y;
                for (j = 0; j < 3; j++)
                {
                    aptBezier[j + 1].x = pepd->pd.pptfx[i + j].x;
                    aptBezier[j + 1].y = pepd->pd.pptfx[i + j].y;
                }

                pptFlat = GDI_Bezier(aptBezier, 4, &cFlat);
                if (pptFlat == NULL)
                {
                    EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
                    return FALSE;
                }
                for (j = 1; j < cFlat && bResult; j++)
                {
                    ptfx.x = pptFlat[j].x;
                    ptfx.y = pptFlat[j].y;
                    bResult = pfnSegment(pvContext, &ptfxCurrent, &ptfx);
                    ptfxCurrent = ptfx;
                }
                ExFreePoolWithTag(pptFlat, TAG_BEZIER);
                if (!bResult)
                    return FALSE;
            }
        }
        else
        {
            for (; i < pepd->pd.count; i++)
            {
                if (!pfnSegment(pvContext, &ptfxCurrent, &pepd->pd.pptfx[i]))
                    return FALSE;
                ptfxCurrent = pepd->pd.pptfx[i];
            }
        }

        if (pepd->pd.flags & PD_ENDSUBPATH)
        {
            if ((bCloseAll || (pepd->pd.flags & PD_CLOSEFIGURE)) &&
                !pfnSegment(pvContext, &ptfxCurrent, &ptfxStart))
            {
                return FALSE;
            }
            ptfxCurrent = ptfxStart;
            bOpen = FALSE;
        }
    }

    if (bOpen && bCloseAll)
        return pfnSegment(pvContext, &ptfxCurrent, &ptfxStart);
    return TRUE;
}

static
BOOL
EngpAddEdge(
    _Inout_ PVOID pvContext,
    _In_ const POINTFIX *pptfxA,
    _In_ const POINTFIX *pptfxB)
{
    PENGP_EDGE_LIST pList = pvContext;
    const POINTFIX *pptfxTop = pptfxA, *pptfxBottom = pptfxB;
    PENGP_EDGE pEdge, pNew;
    LONG lDirection = 1;
    LONG yFirst, yEnd;

    if (pptfxA->x > ENGP_FIX_LIMIT || pptfxA->x < -ENGP_FIX_LIMIT ||
        pptfxA->y > ENGP_FIX_LIMIT || pptfxA->y < -ENGP_FIX_LIMIT ||
        pptfxB->x > ENGP_FIX_LIMIT || pptfxB->x < -ENGP_FIX_LIMIT ||
        pptfxB->y > ENGP_FIX_LIMIT || pptfxB->y < -ENGP_FIX_LIMIT)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (pptfxA->y > pptfxB->y)
    {
        pptfxTop = pptfxB;
        pptfxBottom = pptfxA;
        lDirection = -1;
    }

    yFirst = EngpFixCeil(pptfxTop->y);
    yEnd = EngpFixCeil(pptfxBottom->y);
    if (yFirst >= yEnd)
        return TRUE;

    if (pList->cEdges == pList->cMax)
    {
        ULONG cMax = pList->cMax ? pList->cMax * 2 : ENGP_INITIAL_EDGES;

        if (cMax > MAXLONG / sizeof(ENGP_EDGE))
        {
            EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        pNew = ExAllocatePoolWithTag(PagedPool, cMax * sizeof(ENGP_EDGE), GDITAG_PATHOBJ);
        if (pNew == NULL)
        {
            EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        if (pList->pEdges != NULL)
        {
            RtlCopyMemory(pNew, pList->pEdges, pList->cEdges * sizeof(ENGP_EDGE));
            ExFreePoolWithTag(pList->pEdges, GDITAG_PATHOBJ);
        }
        pList->pEdges = pNew;
        pList->cMax = cMax;
    }

    ASSERT(pList->cEdges < pList->cMax);
    pEdge = &pList->pEdges[pList->cEdges++];
    pEdge->yFirst = yFirst;
    pEdge->yEnd = yEnd;
    pEdge->fxTopX = pptfxTop->x;
    pEdge->fxTopY = pptfxTop->y;
    pEdge->dx = pptfxBottom->x - pptfxTop->x;
    pEdge->dy = pptfxBottom->y - pptfxTop->y;
    pEdge->lDirection = lDirection;
    ASSERT(pEdge->dy > 0);
    return TRUE;
}

static
INT
__cdecl
EngpCompareEdges(
    const void *pvA,
    const void *pvB)
{
    const ENGP_EDGE *pA = pvA, *pB = pvB;

    return (pA->yFirst > pB->yFirst) - (pA->yFirst < pB->yFirst);
}

static
LONG
EngpEdgeCrossing(
    _In_ const ENGP_EDGE *pEdge,
    _In_ LONG y)
{
    LONGLONG n;

    ASSERT(y >= pEdge->yFirst);
    ASSERT(y < pEdge->yEnd);
    n = (LONGLONG)pEdge->fxTopX * pEdge->dy + ((LONGLONG)y * 16 - pEdge->fxTopY) * pEdge->dx;
    return (LONG)EngpCeilDivide(n, (LONGLONG)pEdge->dy * 16);
}

static
BOOL
EngpFlushSpan(
    _Inout_ PENGP_FILL pFill)
{
    if (!pFill->bPending)
        return TRUE;

    pFill->bPending = FALSE;
    return EngBitBlt(pFill->pso,
                     NULL,
                     NULL,
                     pFill->pco,
                     NULL,
                     &pFill->rclPending,
                     NULL,
                     NULL,
                     pFill->pbo,
                     pFill->pptlBrushOrg,
                     pFill->rop4);
}

static
BOOL
EngpAddSpan(
    _Inout_ PENGP_FILL pFill,
    _In_ LONG y,
    _In_ LONG xLeft,
    _In_ LONG xRight)
{
    xLeft = max(xLeft, pFill->rclBounds.left);
    xRight = min(xRight, pFill->rclBounds.right);
    if (xLeft >= xRight)
        return TRUE;

    if (pFill->bPending && pFill->rclPending.bottom == y &&
        pFill->rclPending.left == xLeft && pFill->rclPending.right == xRight)
    {
        pFill->rclPending.bottom++;
        return TRUE;
    }

    if (!EngpFlushSpan(pFill))
        return FALSE;

    pFill->rclPending.left = xLeft;
    pFill->rclPending.top = y;
    pFill->rclPending.right = xRight;
    pFill->rclPending.bottom = y + 1;
    pFill->bPending = TRUE;
    return TRUE;
}

static
BOOL
EngpFillEdges(
    _Inout_ PENGP_FILL pFill,
    _Inout_ PENGP_EDGE_LIST pList,
    _In_ BOOLEAN bWinding)
{
    PENGP_CROSSING pCrossings;
    PULONG piActive;
    ULONG cActive = 0, iNext = 0, cCrossings, i, j;
    LONG y, xStart = 0, lWinding;
    BOOLEAN bInside, bWasInside;
    BOOL bResult = TRUE;

    if (pList->cEdges == 0)
        return TRUE;

    EngSort((PBYTE)pList->pEdges, pList->cEdges, sizeof(ENGP_EDGE), EngpCompareEdges);

    pCrossings = ExAllocatePoolWithTag(PagedPool,
                                       pList->cEdges * (sizeof(ENGP_CROSSING) + sizeof(ULONG)),
                                       GDITAG_PATHOBJ);
    if (pCrossings == NULL)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    piActive = (PULONG)&pCrossings[pList->cEdges];

    y = max(pFill->rclBounds.top, pList->pEdges[0].yFirst);
    while (bResult && y < pFill->rclBounds.bottom)
    {
        for (i = 0, j = 0; i < cActive; i++)
        {
            if (pList->pEdges[piActive[i]].yEnd > y)
                piActive[j++] = piActive[i];
        }
        cActive = j;

        while (iNext < pList->cEdges && pList->pEdges[iNext].yFirst <= y)
        {
            if (pList->pEdges[iNext].yEnd > y)
                piActive[cActive++] = iNext;
            iNext++;
        }
        ASSERT(cActive <= pList->cEdges);

        if (cActive == 0)
        {
            if (iNext == pList->cEdges)
                break;
            ASSERT(pList->pEdges[iNext].yFirst > y);
            y = pList->pEdges[iNext].yFirst;
            continue;
        }

        for (cCrossings = 0; cCrossings < cActive; cCrossings++)
        {
            const ENGP_EDGE *pEdge = &pList->pEdges[piActive[cCrossings]];
            LONG x = EngpEdgeCrossing(pEdge, y);

            for (i = cCrossings; i > 0 && pCrossings[i - 1].x > x; i--)
                pCrossings[i] = pCrossings[i - 1];
            pCrossings[i].x = x;
            pCrossings[i].lDirection = pEdge->lDirection;
        }

        lWinding = 0;
        bWasInside = FALSE;
        for (i = 0; i < cCrossings && bResult; i++)
        {
            lWinding += bWinding ? pCrossings[i].lDirection : 1;
            bInside = bWinding ? (lWinding != 0) : (lWinding & 1);
            if (bInside && !bWasInside)
                xStart = pCrossings[i].x;
            else if (!bInside && bWasInside)
                bResult = EngpAddSpan(pFill, y, xStart, pCrossings[i].x);
            bWasInside = bInside;
        }
        ASSERT(!bResult || !bWasInside);
        y++;
    }

    ExFreePoolWithTag(pCrossings, GDITAG_PATHOBJ);
    return bResult && EngpFlushSpan(pFill);
}

BOOL
APIENTRY
EngFillPath(
    IN SURFOBJ   *pso,
    IN PATHOBJ   *ppo,
    IN CLIPOBJ   *pco,
    IN BRUSHOBJ  *pbo,
    IN POINTL    *pptlBrushOrg,
    IN MIX        mix,
    IN FLONG      flOptions)
{
    PEPATHOBJ pepo = (PEPATHOBJ)ppo;
    ENGP_EDGE_LIST List = { NULL, 0, 0 };
    ENGP_FILL Fill;
    BOOL bResult;

    if (pso == NULL || pepo == NULL || pepo->pPath == NULL)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    RtlZeroMemory(&Fill, sizeof(Fill));
    Fill.pso = pso;
    Fill.pco = pco;
    Fill.pbo = pbo;
    Fill.pptlBrushOrg = pptlBrushOrg;
    Fill.rop4 = MIX_TO_ROP4(mix);
    Fill.rclBounds.right = pso->sizlBitmap.cx;
    Fill.rclBounds.bottom = pso->sizlBitmap.cy;
    if (pco != NULL && pco->iDComplexity != DC_TRIVIAL &&
        !RECTL_bIntersectRect(&Fill.rclBounds, &Fill.rclBounds, &pco->rclBounds))
    {
        return TRUE;
    }

    bResult = EngpWalkPath(pepo, TRUE, EngpAddEdge, &List) &&
              EngpFillEdges(&Fill, &List, (flOptions & FP_WINDINGMODE) != 0);

    if (List.pEdges != NULL)
        ExFreePoolWithTag(List.pEdges, GDITAG_PATHOBJ);
    return bResult;
}

static
BOOL
EngpStrokeSegment(
    _Inout_ PVOID pvContext,
    _In_ const POINTFIX *pptfxA,
    _In_ const POINTFIX *pptfxB)
{
    PENGP_STROKE pStroke = pvContext;
    LONG x1, y1, x2, y2;
    RECTL rclBounds;

    /* FIXME: fractional end points are rounded instead of following the diamond convention */
    x1 = EngpFixRound(pptfxA->x);
    y1 = EngpFixRound(pptfxA->y);
    x2 = EngpFixRound(pptfxB->x);
    y2 = EngpFixRound(pptfxB->y);
    if (x1 == x2 && y1 == y2)
        return TRUE;

    rclBounds.left = min(x1, x2);
    rclBounds.top = min(y1, y2);
    rclBounds.right = max(x1, x2) + 1;
    rclBounds.bottom = max(y1, y2) + 1;
    return EngLineTo(pStroke->pso, pStroke->pco, pStroke->pbo, x1, y1, x2, y2, &rclBounds, pStroke->mix);
}

static
BOOLEAN
EngpIsSolidCosmeticLine(
    _In_ const LINEATTRS *plineattrs)
{
    return !(plineattrs->fl & (LA_GEOMETRIC | LA_ALTERNATE | LA_STYLED)) &&
           plineattrs->pstyle == NULL &&
           plineattrs->elWidth.l <= 1;
}

BOOL
APIENTRY
EngStrokePath(
    IN SURFOBJ  *pso,
    IN PATHOBJ  *ppo,
    IN CLIPOBJ  *pco,
    IN XFORMOBJ  *pxo,
    IN BRUSHOBJ  *pbo,
    IN POINTL  *pptlBrushOrg,
    IN LINEATTRS  *plineattrs,
    IN MIX  mix)
{
    PEPATHOBJ pepo = (PEPATHOBJ)ppo;
    ENGP_STROKE Stroke;

    UNREFERENCED_PARAMETER(pxo);
    UNREFERENCED_PARAMETER(pptlBrushOrg);

    if (pso == NULL || pepo == NULL || pepo->pPath == NULL || pbo == NULL || plineattrs == NULL)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return DDI_ERROR;
    }

    if (!EngpIsSolidCosmeticLine(plineattrs))
    {
        /* TODO: styled, wide and geometric lines, which GDI never hands to DrvStrokePath */
        EngSetLastError(ERROR_NOT_SUPPORTED);
        return DDI_ERROR;
    }

    Stroke.pso = pso;
    Stroke.pco = pco;
    Stroke.pbo = pbo;
    Stroke.mix = mix;
    return EngpWalkPath(pepo, FALSE, EngpStrokeSegment, &Stroke);
}

static
VOID
EngpClampInterval(
    _Inout_ LONGLONG *pllFirst,
    _Inout_ LONGLONG *pllLast,
    _In_ LONG lStart,
    _In_ LONG lSign,
    _In_ LONG lLow,
    _In_ LONG lHigh)
{
    LONGLONG llFirst, llLast;

    if (lSign >= 0)
    {
        llFirst = (LONGLONG)lLow - lStart;
        llLast = (LONGLONG)lHigh - 1 - lStart;
    }
    else
    {
        llFirst = (LONGLONG)lStart - lHigh + 1;
        llLast = (LONGLONG)lStart - lLow;
    }
    *pllFirst = max(*pllFirst, llFirst);
    *pllLast = min(*pllLast, llLast);
}

static
BOOLEAN
EngpClipLineToRect(
    _In_ const POINTFIX *pptfxA,
    _In_ const POINTFIX *pptfxB,
    _In_ const RECTL *prcl,
    _Out_ RUN *prun)
{
    LONG x1 = EngpFixRound(pptfxA->x), y1 = EngpFixRound(pptfxA->y);
    LONG dx = EngpFixRound(pptfxB->x) - x1, dy = EngpFixRound(pptfxB->y) - y1;
    LONG cMajor = max(abs(dx), abs(dy)), cMinor = min(abs(dx), abs(dy));
    LONGLONG llFirst = 0, llLast = (LONGLONG)cMajor - 1, llStep = 0, llStepLast = cMinor, llHalf = cMajor >> 1;

    prun->iStart = prun->iStop = 0;
    if (cMajor == 0 || RECTL_bIsEmptyRect(prcl))
        return FALSE;

    if (abs(dx) >= abs(dy))
    {
        EngpClampInterval(&llFirst, &llLast, x1, dx, prcl->left, prcl->right);
        EngpClampInterval(&llStep, &llStepLast, y1, dy, prcl->top, prcl->bottom);
    }
    else
    {
        EngpClampInterval(&llFirst, &llLast, y1, dy, prcl->top, prcl->bottom);
        EngpClampInterval(&llStep, &llStepLast, x1, dx, prcl->left, prcl->right);
    }
    if (llStep > llStepLast)
        return FALSE;

    if (cMinor != 0)
    {
        llFirst = max(llFirst, EngpCeilDivide(llStep * cMajor - llHalf, cMinor));
        llLast = min(llLast, EngpFloorDivide((llStepLast + 1) * cMajor - llHalf - 1, cMinor));
    }
    if (llFirst > llLast)
        return FALSE;

    ASSERT(llFirst >= 0);
    ASSERT(llLast < cMajor);
    prun->iStart = (LONG)llFirst;
    prun->iStop = (LONG)llLast;
    return TRUE;
}

static
BOOLEAN
EngpNextClipSegment(
    _Inout_ PEPATHOBJ pepo)
{
    PCLIPLINEENUM pEnum = &pepo->ClipLines;
    PEXTPATHDATA pepd;

    pEnum->iRect = 0;
    while ((pepd = pEnum->pepd) != NULL)
    {
        ASSERT(!(pepd->pd.flags & PD_BEZIERS));
        if (pEnum->iPoint == 0 && (pepd->pd.flags & PD_BEGINSUBPATH) && pepd->pd.count != 0)
        {
            pEnum->ptfxStart = pEnum->ptfxB = pepd->pd.pptfx[0];
            pEnum->iPoint = 1;
        }

        if (pEnum->iPoint < pepd->pd.count)
        {
            pEnum->ptfxA = pEnum->ptfxB;
            pEnum->ptfxB = pepd->pd.pptfx[pEnum->iPoint++];
            return TRUE;
        }

        pEnum->pepd = pepd->ppdNext;
        pEnum->iPoint = 0;
        if (pepd->pd.flags & PD_CLOSEFIGURE)
        {
            pEnum->ptfxA = pEnum->ptfxB;
            pEnum->ptfxB = pEnum->ptfxStart;
            return TRUE;
        }
    }
    return FALSE;
}

VOID
APIENTRY
PATHOBJ_vEnumStartClipLines(
    IN PATHOBJ  *ppo,
    IN CLIPOBJ  *pco,
    IN SURFOBJ  *pso,
    IN LINEATTRS  *pla)
{
    PEPATHOBJ pepo = (PEPATHOBJ)ppo;
    PCLIPLINEENUM pEnum;

    if (pepo == NULL || pepo->pPath == NULL || pso == NULL || pla == NULL)
        return;

    pEnum = &pepo->ClipLines;
    RtlZeroMemory(pEnum, sizeof(*pEnum));
    if (!EngpIsSolidCosmeticLine(pla) || (ppo->fl & PO_BEZIERS))
    {
        /* TODO: styled and wide cosmetic lines, which GDI never hands to DrvStrokePath */
        return;
    }

    pEnum->rclSurface.right = pso->sizlBitmap.cx;
    pEnum->rclSurface.bottom = pso->sizlBitmap.cy;
    pEnum->pco = pco;
    pEnum->pepd = pepo->pPath->ppdFirst;
    pEnum->bSegment = EngpNextClipSegment(pepo);
}

BOOL
APIENTRY
PATHOBJ_bEnumClipLines(
    IN PATHOBJ  *ppo,
    IN ULONG  cb,
    OUT CLIPLINE  *pcl)
{
    PEPATHOBJ pepo = (PEPATHOBJ)ppo;
    PCLIPLINEENUM pEnum;
    const XCLIPOBJ *pxco;
    const RECTL *prcl;
    RECTL rcl;
    ULONG cRunsMax, cRects = 1;

    if (pcl == NULL || cb < FIELD_OFFSET(CLIPLINE, arun) + sizeof(RUN))
        return FALSE;

    RtlZeroMemory(pcl, FIELD_OFFSET(CLIPLINE, arun));
    if (pepo == NULL || pepo->pPath == NULL)
        return FALSE;

    pEnum = &pepo->ClipLines;
    cRunsMax = (cb - FIELD_OFFSET(CLIPLINE, arun)) / sizeof(RUN);
    prcl = &pEnum->rclSurface;
    if (pEnum->pco != NULL && pEnum->pco->iDComplexity != DC_TRIVIAL)
    {
        pxco = (const XCLIPOBJ *)pEnum->pco;
        prcl = &pEnum->pco->rclBounds;
        if (pEnum->pco->iDComplexity == DC_COMPLEX)
        {
            prcl = pxco->Rects;
            cRects = pxco->RectCount;
            ASSERT(prcl != NULL);
        }
    }

    while (pEnum->bSegment)
    {
        pcl->ptfxA = pEnum->ptfxA;
        pcl->ptfxB = pEnum->ptfxB;
        while (pEnum->iRect < cRects && pcl->c < cRunsMax)
        {
            if (RECTL_bIntersectRect(&rcl, &prcl[pEnum->iRect], &pEnum->rclSurface) &&
                EngpClipLineToRect(&pEnum->ptfxA, &pEnum->ptfxB, &rcl, &pcl->arun[pcl->c]))
            {
                pcl->c++;
            }
            pEnum->iRect++;
        }

        if (pEnum->iRect < cRects)
            return TRUE;

        pEnum->bSegment = EngpNextClipSegment(pepo);
        if (pcl->c != 0)
            return pEnum->bSegment;
    }

    return FALSE;
}

BOOLEAN
NTAPI
EngpDriverFillsPaths(
    _In_ SURFOBJ *pso,
    _In_ FLONG flOptions,
    _In_ BOOLEAN bBeziers)
{
    SURFACE *psurf = CONTAINING_RECORD(pso, SURFACE, SurfObj);
    PDEVOBJ *ppdev = (PDEVOBJ *)pso->hdev;

    return (psurf->flags & HOOK_FILLPATH) && ppdev != NULL &&
           ppdev->DriverFunctions.FillPath != NULL &&
           EngpCapsAllowFill(ppdev->devinfo.flGraphicsCaps, flOptions, bBeziers);
}

ENGP_DRIVER_DRAW
NTAPI
EngpDriverFillPath(
    _Inout_ SURFOBJ *pso,
    _In_ PENGPATH pep,
    _In_opt_ CLIPOBJ *pco,
    _In_ BRUSHOBJ *pbo,
    _In_ POINTL *pptlBrushOrg,
    _In_ MIX mix,
    _In_ FLONG flOptions)
{
    PDEVOBJ *ppdev = (PDEVOBJ *)pso->hdev;

    ASSERT(pep->epo.pPath == &pep->path);
    ASSERT(flOptions == FP_ALTERNATEMODE || flOptions == FP_WINDINGMODE);

    if (!EngpDriverFillsPaths(pso, flOptions, (pep->epo.po.fl & PO_BEZIERS) != 0))
        return EngpDriverDrawNotHandled;

    PATHOBJ_vEnumStart(&pep->epo.po);
    return EngpClassifyDriverDraw(ppdev->DriverFunctions.FillPath(pso,
                                                                  &pep->epo.po,
                                                                  pco,
                                                                  pbo,
                                                                  pptlBrushOrg,
                                                                  mix,
                                                                  flOptions));
}

ENGP_DRIVER_DRAW
NTAPI
EngpDriverStrokeLines(
    _Inout_ SURFOBJ *pso,
    _In_opt_ CLIPOBJ *pco,
    _In_ BRUSHOBJ *pbo,
    _In_reads_(cpt) const POINT *ppt,
    _In_ ULONG cpt,
    _In_ MIX mix,
    _In_ BOOLEAN bIntegers)
{
    SURFACE *psurf = CONTAINING_RECORD(pso, SURFACE, SurfObj);
    PDEVOBJ *ppdev = (PDEVOBJ *)pso->hdev;
    ENGP_DRIVER_DRAW Result;
    LINEATTRS LineAttrs;
    POINTL ptlBrushOrg = { 0, 0 };
    ENGPATH Path;

    if (!(psurf->flags & HOOK_STROKEPATH) || ppdev == NULL ||
        ppdev->DriverFunctions.StrokePath == NULL || pbo->iSolidColor == 0xFFFFFFFF)
    {
        return EngpDriverDrawNotHandled;
    }

    if (!ENGPATH_bInit(&Path, ppt, NULL, cpt, NULL, FALSE, bIntegers))
        return EngpDriverDrawNotHandled;

    RtlZeroMemory(&LineAttrs, sizeof(LineAttrs));
    LineAttrs.elWidth.l = 1;
    mix = (mix & 0xFF) | ((mix & 0xFF) << 8);

    PATHOBJ_vEnumStart(&Path.epo.po);
    Result = EngpClassifyDriverDraw(ppdev->DriverFunctions.StrokePath(pso,
                                                                      &Path.epo.po,
                                                                      pco,
                                                                      NULL,
                                                                      pbo,
                                                                      &ptlBrushOrg,
                                                                      &LineAttrs,
                                                                      mix));
    ENGPATH_vCleanup(&Path);
    return Result;
}

BOOL
FASTCALL
PATH_DriverFill(
    _In_ PDC dc,
    _In_ PPATH pPath,
    _In_opt_ PBRUSH pbrFill,
    _Out_ BOOL *pbResult)
{
    PDC_ATTR pdcattr = dc->pdcattr;
    SURFACE *psurf = dc->dclevel.pSurface;
    FLONG flOptions = (pdcattr->jFillMode == WINDING) ? FP_WINDINGMODE : FP_ALTERNATEMODE;
    ENGP_DRIVER_DRAW Result;
    EBRUSHOBJ eboFill;
    BRUSHOBJ *pbo;
    ENGPATH Path;
    RECTL rcl;
    DWORD rop2Fg;
    MIX mix;
    INT i;

    *pbResult = FALSE;
    if (psurf == NULL || pPath->numEntriesUsed < 2 ||
        !EngpDriverFillsPaths(&psurf->SurfObj, flOptions, FALSE))
    {
        return FALSE;
    }

    if (!ENGPATH_bInit(&Path,
                       pPath->pPoints,
                       pPath->pFlags,
                       pPath->numEntriesUsed,
                       &dc->ptlDCOrig,
                       FALSE,
                       FALSE))
    {
        return FALSE;
    }

    rcl.left = rcl.right = pPath->pPoints[0].x;
    rcl.top = rcl.bottom = pPath->pPoints[0].y;
    for (i = 1; i < pPath->numEntriesUsed; i++)
    {
        rcl.left = min(rcl.left, pPath->pPoints[i].x);
        rcl.top = min(rcl.top, pPath->pPoints[i].y);
        rcl.right = max(rcl.right, pPath->pPoints[i].x);
        rcl.bottom = max(rcl.bottom, pPath->pPoints[i].y);
    }
    rcl.left += dc->ptlDCOrig.x;
    rcl.top += dc->ptlDCOrig.y;
    rcl.right += dc->ptlDCOrig.x;
    rcl.bottom += dc->ptlDCOrig.y;

    DC_vPrepareDCsForBlit(dc, &rcl, NULL, NULL);
    DC_vForgetOutline(dc, (const RECT *)&rcl);
    psurf = dc->dclevel.pSurface;

    if (((pbrFill != NULL) ? pbrFill : dc->eboFill.pbrush)->flAttrs & BR_IS_NULL)
    {
        DC_vFinishBlit(dc, NULL);
        ENGPATH_vCleanup(&Path);
        return FALSE;
    }

    if (pbrFill != NULL)
    {
        EBRUSHOBJ_vInit(&eboFill, pbrFill, psurf, 0x00FFFFFF, 0, NULL);
        pbo = &eboFill.BrushObject;
    }
    else
    {
        pbo = &dc->eboFill.BrushObject;
    }

    rop2Fg = FIXUP_ROP2(pdcattr->jROP2);
    mix = rop2Fg | (pdcattr->jBkMode == OPAQUE ? rop2Fg : R2_NOP) << 8;
    Result = EngpDriverFillPath(&psurf->SurfObj,
                                &Path,
                                (CLIPOBJ *)&dc->co,
                                pbo,
                                &dc->ptlFillOrigin,
                                mix,
                                flOptions);

    DC_vFinishBlit(dc, NULL);
    if (pbrFill != NULL)
        EBRUSHOBJ_vCleanup(&eboFill);

    if (Result == EngpDriverDrawDone && (dc->fs & (DC_ACCUM_APP | DC_ACCUM_WMGR)) &&
        RECTL_bIntersectRect(&rcl, &rcl, &dc->erclClip))
    {
        IntUpdateBoundsRect(dc, &rcl);
    }

    ENGPATH_vCleanup(&Path);
    *pbResult = (Result == EngpDriverDrawDone);
    return Result != EngpDriverDrawNotHandled;
}
