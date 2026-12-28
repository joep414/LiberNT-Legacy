/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS Win32k subsystem
 * PURPOSE:          GDI BitBlt Functions
 * FILE:             win32ss/gdi/eng/bitblt.c
 * PROGRAMERS:       Jason Filby
 *                   Timo Kreuzer
 *                   Doug Lyons
 *
 * WARNING: Modify this file with extreme caution. It is very sensitive to timing changes.
 *   Adding code can cause the system to show a Fatal Exception Error and fail to boot!.
 *   This is especially true in CallDibBitBlt, IntEngBitBlt and EngBitBlt (even DPRINT's).
 */

#include <win32k.h>

#define NDEBUG
#include <debug.h>

XCLIPOBJ gxcoTrivial =
{
    /* CLIPOBJ */
    {
        0, /* iUniq */
        {LONG_MIN, LONG_MIN, LONG_MAX, LONG_MAX}, /* rclBounds */
        DC_TRIVIAL,    /* idCOmplexity */
        FC_RECT,       /* iFComplexity */
        TC_RECTANGLES, /* iMode */
        0              /* fjOptions */
    },
    { 0, {0,0,0,0}, 0},
    0, {0,0,0,0}, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

typedef BOOLEAN (APIENTRY *PBLTRECTFUNC)(SURFOBJ* OutputObj,
                                        SURFOBJ* InputObj,
                                        SURFOBJ* Mask,
                                        XLATEOBJ* ColorTranslation,
                                        RECTL* OutputRect,
                                        POINTL* InputPoint,
                                        POINTL* MaskOrigin,
                                        BRUSHOBJ* pbo,
                                        POINTL* BrushOrigin,
                                        ROP4 Rop4);

static BOOLEAN APIENTRY
BltMask(SURFOBJ* psoDest,
        SURFOBJ* psoSource,
        SURFOBJ* psoMask,
        XLATEOBJ* ColorTranslation,
        RECTL* prclDest,
        POINTL* pptlSource,
        POINTL* pptlMask,
        BRUSHOBJ* pbo,
        POINTL* pptlBrush,
        ROP4 Rop4)
{
    LONG x, y, cx, cy;
    BYTE *pjMskLine, *pjMskCurrent;
    BYTE fjMaskBit0, fjMaskBit;
    /* Pattern brushes */
    SURFOBJ *psoPattern;
    ULONG PatternWidth = 0, PatternHeight = 0;
    LONG PatternX0 = 0, PatternX = 0, PatternY = 0;
    LONG SrcX = 0, SrcY = 0;
    PFN_DIB_PutPixel fnDest_PutPixel = NULL;
    PFN_DIB_GetPixel fnPattern_GetPixel = NULL, fnSrc_GetPixel = NULL, fnDest_GetPixel;
    ULONG Pattern = 0, Source = 0, Dest = 0;
    DWORD fgndRop, bkgndRop;

    ASSERT(IS_VALID_ROP4(Rop4));
    ASSERT(psoMask->iBitmapFormat == BMF_1BPP);

    fgndRop = ROP4_FGND(Rop4);
    bkgndRop = ROP4_BKGND(Rop4);

    //DPRINT1("Rop4 : 0x%08x\n", Rop4);

    /* Determine pattern */
    if (pbo && pbo->iSolidColor == 0xFFFFFFFF)
    {
        psoPattern = BRUSHOBJ_psoPattern(pbo);
        if (psoPattern)
        {
            PatternWidth = psoPattern->sizlBitmap.cx;
            PatternHeight = psoPattern->sizlBitmap.cy;
            fnPattern_GetPixel = DibFunctionsForBitmapFormat[psoPattern->iBitmapFormat].DIB_GetPixel;
        }
    }
    else
        psoPattern = NULL;

    cx = prclDest->right - prclDest->left;
    cy = prclDest->bottom - prclDest->top;
    if (pptlMask->x < 0 || pptlMask->y < 0 ||
        (LONGLONG)pptlMask->x + cx > psoMask->sizlBitmap.cx ||
        (LONGLONG)pptlMask->y + cy > psoMask->sizlBitmap.cy)
    {
        return FALSE;
    }

    pjMskLine = (PBYTE)psoMask->pvScan0 + pptlMask->y * psoMask->lDelta + (pptlMask->x >> 3);
    fjMaskBit0 = 0x80 >> (pptlMask->x & 0x07);

    fnDest_PutPixel = DibFunctionsForBitmapFormat[psoDest->iBitmapFormat].DIB_PutPixel;
    fnDest_GetPixel = DibFunctionsForBitmapFormat[psoDest->iBitmapFormat].DIB_GetPixel;

    /* Do we have a source */
    if(psoSource)
    {
        /* Sanity check */
        ASSERT(ROP4_USES_SOURCE(Rop4));
        fnSrc_GetPixel = DibFunctionsForBitmapFormat[psoSource->iBitmapFormat].DIB_GetPixel;
        SrcY = pptlSource->y;
        SrcX = pptlSource->x;
    }

    if (psoPattern)
    {
        PatternY = (prclDest->top - pptlBrush->y) % PatternHeight;
        if (PatternY < 0)
        {
            PatternY += PatternHeight;
        }
        PatternX0 = (prclDest->left - pptlBrush->x) % PatternWidth;
        if (PatternX0 < 0)
        {
            PatternX0 += PatternWidth;
        }
        PatternX = PatternX0;
    }
    else
    {
        Pattern = pbo ? pbo->iSolidColor : 0;
    }

    for (y = prclDest->top; y < prclDest->bottom; y++)
    {
        pjMskCurrent = pjMskLine;
        fjMaskBit = fjMaskBit0;

        for (x = prclDest->left; x < prclDest->right; x++)
        {
            Rop4 = (*pjMskCurrent & fjMaskBit) ? fgndRop : bkgndRop;

            if(psoPattern)
            {
                if(ROP4_USES_PATTERN(Rop4))
                    Pattern = fnPattern_GetPixel(psoPattern, PatternX, PatternY);
                PatternX++;
                PatternX %= PatternWidth;
            }

            if(psoSource)
            {
                if(ROP4_USES_SOURCE(Rop4))
                {
                    Source = XLATEOBJ_iXlate(ColorTranslation,
                                             fnSrc_GetPixel(psoSource, SrcX, SrcY));
                }
                SrcX++;
            }

            if(ROP4_USES_DEST(Rop4))
                Dest = fnDest_GetPixel(psoDest, x, y);

            fnDest_PutPixel(psoDest,
                            x,
                            y,
                            DIB_DoRop(Rop4,
                                      Dest,
                                      Source,
                                      Pattern));
            fjMaskBit = _rotr8(fjMaskBit, 1);
            pjMskCurrent += (fjMaskBit >> 7);
        }
        pjMskLine += psoMask->lDelta;
        if(psoPattern)
        {
            PatternY++;
            PatternY %= PatternHeight;
            PatternX = PatternX0;
        }
        if(psoSource)
        {
            SrcY++;
            SrcX = pptlSource->x;
        }
    }

    return TRUE;
}

#ifndef _USE_DIBLIB_

static BOOLEAN APIENTRY
BltPatCopy(SURFOBJ* Dest,
           SURFOBJ* Source,
           SURFOBJ* Mask,
           XLATEOBJ* ColorTranslation,
           RECTL* DestRect,
           POINTL* SourcePoint,
           POINTL* MaskPoint,
           BRUSHOBJ* pbo,
           POINTL* BrushPoint,
           DWORD Rop4)
{
    // These functions are assigned if we're working with a DIB
    // The assigned functions depend on the bitsPerPixel of the DIB

    DibFunctionsForBitmapFormat[Dest->iBitmapFormat].DIB_ColorFill(Dest, DestRect, pbo ? pbo->iSolidColor : 0);

    return TRUE;
}

static BOOLEAN APIENTRY
CallDibBitBlt(SURFOBJ* OutputObj,
              SURFOBJ* InputObj,
              SURFOBJ* Mask,
              XLATEOBJ* ColorTranslation,
              RECTL* OutputRect,
              POINTL* InputPoint,
              POINTL* MaskOrigin,
              BRUSHOBJ* pbo,
              POINTL* BrushOrigin,
              ROP4 Rop4)
{
    BLTINFO BltInfo;
    SURFOBJ *psoPattern;
    BOOLEAN Result;
    HBITMAP hbmTemp = NULL;
    SURFOBJ *psoTemp = NULL;

    if ((InputObj == OutputObj) &&
        ((OutputObj->iBitmapFormat == BMF_1BPP) || (OutputObj->iBitmapFormat == BMF_4BPP) ||
         (OutputObj->iBitmapFormat == BMF_24BPP)))
    {
        RECTL rclDst = *OutputRect, rclSrc, rclOverlap;

        RECTL_vMakeWellOrdered(&rclDst);
        rclSrc.left = InputPoint->x;
        rclSrc.top = InputPoint->y;
        rclSrc.right = rclSrc.left + (rclDst.right - rclDst.left);
        rclSrc.bottom = rclSrc.top + (rclDst.bottom - rclDst.top);

        if (RECTL_bIntersectRect(&rclOverlap, &rclSrc, &rclDst))
        {
            SIZEL sizl;

            sizl.cx = rclSrc.right - rclSrc.left;
            sizl.cy = rclSrc.bottom - rclSrc.top;
            hbmTemp = EngCreateBitmap(sizl, 0, OutputObj->iBitmapFormat, BMF_TOPDOWN, NULL);
            if (hbmTemp)
                psoTemp = EngLockSurface((HSURF)hbmTemp);
            if (psoTemp)
            {
                RtlZeroMemory(&BltInfo, sizeof(BltInfo));
                BltInfo.DestSurface = psoTemp;
                BltInfo.SourceSurface = InputObj;
                BltInfo.XlateSourceToDest = &gexloTrivial.xlo;
                BltInfo.DestRect.right = sizl.cx;
                BltInfo.DestRect.bottom = sizl.cy;
                BltInfo.SourcePoint = *InputPoint;
                DibFunctionsForBitmapFormat[psoTemp->iBitmapFormat].DIB_BitBltSrcCopy(&BltInfo);
                InputObj = psoTemp;
            }
        }
    }

    BltInfo.DestSurface = OutputObj;
    BltInfo.SourceSurface = InputObj;
    BltInfo.PatternSurface = NULL;
    BltInfo.XlateSourceToDest = ColorTranslation;
    BltInfo.DestRect = *OutputRect;
    BltInfo.SourcePoint = *InputPoint;
    if (psoTemp)
    {
        BltInfo.SourcePoint.x = 0;
        BltInfo.SourcePoint.y = 0;
    }

    if ((Rop4 & 0xFF) == R3_OPINDEX_SRCCOPY)
    {
        Result = DibFunctionsForBitmapFormat[OutputObj->iBitmapFormat].DIB_BitBltSrcCopy(&BltInfo);
        goto Cleanup;
    }

    BltInfo.Brush = pbo;
    BltInfo.BrushOrigin = *BrushOrigin;
    BltInfo.Rop4 = Rop4;

    /* Pattern brush */
    if (ROP4_USES_PATTERN(Rop4) && pbo && pbo->iSolidColor == 0xFFFFFFFF)
    {
        psoPattern = BRUSHOBJ_psoPattern(pbo);
        if (psoPattern)
        {
            BltInfo.PatternSurface = psoPattern;
        }
        else
        {
            /* FIXME: What to do here? */
        }
    }
    else
    {
        psoPattern = NULL;
    }

    /* Make WellOrdered with top < bottom and left < right */
    RECTL_vMakeWellOrdered(&BltInfo.DestRect);

    DPRINT("CallDibBitBlt: BltInfo.DestRect: (%d,%d)-(%d,%d)\n",
           BltInfo.DestRect.left, BltInfo.DestRect.top, BltInfo.DestRect.right, BltInfo.DestRect.bottom);

    Result = DibFunctionsForBitmapFormat[OutputObj->iBitmapFormat].DIB_BitBlt(&BltInfo);

Cleanup:
    if (psoTemp)
        EngUnlockSurface(psoTemp);
    if (hbmTemp)
        EngDeleteSurface((HSURF)hbmTemp);
    return Result;
}

INT __cdecl abs(INT nm);


/*
 * @implemented
 */
BOOL APIENTRY
NtGdiEngBitBlt(
                IN SURFOBJ  *psoTrg,
                IN SURFOBJ  *psoSrc,
                IN SURFOBJ  *psoMask,
                IN CLIPOBJ  *pco,
                IN XLATEOBJ  *pxlo,
                IN RECTL  *prclTrg,
                IN POINTL  *pptlSrc,
                IN POINTL  *pptlMask,
                IN BRUSHOBJ  *pbo,
                IN POINTL  *pptlBrush,
                IN ROP4 Rop4)
{
    UNREFERENCED_PARAMETER(psoTrg);
    UNREFERENCED_PARAMETER(psoSrc);
    UNREFERENCED_PARAMETER(psoMask);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pxlo);
    UNREFERENCED_PARAMETER(prclTrg);
    UNREFERENCED_PARAMETER(pptlSrc);
    UNREFERENCED_PARAMETER(pptlMask);
    UNREFERENCED_PARAMETER(pbo);
    UNREFERENCED_PARAMETER(pptlBrush);
    UNREFERENCED_PARAMETER(Rop4);

    /* TODO: convert the objects of a user-mode printer driver to the kernel's own */
    UNIMPLEMENTED;
    return FALSE;
}

/* TRUE for a surface whose bits only the driver can reach */
static BOOLEAN
IntEngHasNoBits(
    _In_ const SURFOBJ *pso)
{
    return pso->iType != STYPE_BITMAP && (pso->pvScan0 == NULL || pso->lDelta == 0);
}

/*
 * @implemented
 */
BOOL
APIENTRY
EngBitBlt(
    _Inout_ SURFOBJ *psoTrg,
    _In_opt_ SURFOBJ *psoSrc,
    _In_opt_ SURFOBJ *psoMask,
    _In_opt_ CLIPOBJ *pco,
    _In_opt_ XLATEOBJ *pxlo,
    _In_ RECTL *prclTrg,
    _In_opt_ POINTL *pptlSrc,
    _In_opt_ POINTL *pptlMask,
    _In_opt_ BRUSHOBJ *pbo,
    _In_opt_ POINTL *pptlBrush,
    _In_ ROP4 rop4)
{
    BYTE               clippingType;
    RECTL              CombinedRect;
    RECT_ENUM          RectEnum;
    BOOL               EnumMore;
    POINTL             InputPoint;
    RECTL              InputRect;
    RECTL              OutputRect;
    SURFOBJ*           InputObj = 0;
    SURFOBJ*           OutputObj;
    PBLTRECTFUNC       BltRectFunc;
    BOOLEAN            Ret = TRUE;
    RECTL              ClipRect;
    ULONG              i;
    POINTL             Pt;
    ULONG              Direction;
    BOOL               UsesSource, UsesMask;
    POINTL             AdjustedBrushOrigin;
    LONG               lTmp;
    BOOLEAN            bTopToBottom, bLeftToRight;
    POINTL             MaskPoint, MaskPt;
    INTENG_ENTER_LEAVE EnterLeaveSource, EnterLeaveDest;
    BOOLEAN            bCopiedSource = FALSE, bCopiedDest = FALSE;
    POINTL             ptlOutput = {0, 0};

    UsesSource = ROP4_USES_SOURCE(rop4);
    UsesMask = ROP4_USES_MASK(rop4);

    if (prclTrg->left > prclTrg->right)
    {
      bLeftToRight = TRUE;
    }
    else
    {
      bLeftToRight = FALSE;
    }

    if (prclTrg->top > prclTrg->bottom)
    {
      bTopToBottom = TRUE;
    }
    else
    {
      bTopToBottom = FALSE;
    }

    if (rop4 == ROP4_NOOP)
    {
        /* Copy destination onto itself: nop */
        return TRUE;
    }

    //DPRINT1("rop4 : 0x%08x\n", rop4);

    OutputRect = *prclTrg;
    RECTL_vMakeWellOrdered(&OutputRect);

    if (pptlMask)
        MaskPoint = *pptlMask;
    else
        MaskPoint.x = MaskPoint.y = 0;

    DPRINT("EngBitBlt: prclTrg: (%d,%d)-(%d,%d)\n",
           prclTrg->left, prclTrg->top, prclTrg->right, prclTrg->bottom);

    DPRINT("EngBitBlt: OutputRect: (%d,%d)-(%d,%d)\n",
           OutputRect.left, OutputRect.top, OutputRect.right, OutputRect.bottom);

    if (UsesSource)
    {
        if (!psoSrc || !pptlSrc)
        {
            return FALSE;
        }

        /* Make sure we don't try to copy anything outside the valid source
           region */
        InputPoint = *pptlSrc;
        if (InputPoint.x < 0)
        {
            OutputRect.left -= InputPoint.x;
            MaskPoint.x -= InputPoint.x;
            InputPoint.x = 0;
        }
        if (InputPoint.y < 0)
        {
            OutputRect.top -= InputPoint.y;
            MaskPoint.y -= InputPoint.y;
            InputPoint.y = 0;
        }
        if (psoSrc->sizlBitmap.cx < InputPoint.x +
                OutputRect.right - OutputRect.left)
        {
            OutputRect.right = OutputRect.left +
                               psoSrc->sizlBitmap.cx - InputPoint.x;
        }
        if (psoSrc->sizlBitmap.cy < InputPoint.y +
                OutputRect.bottom - OutputRect.top)
        {
            OutputRect.bottom = OutputRect.top +
                                psoSrc->sizlBitmap.cy - InputPoint.y;
        }

        InputRect.left = InputPoint.x;
        InputRect.right = InputPoint.x + (OutputRect.right - OutputRect.left);
        InputRect.top = InputPoint.y;
        InputRect.bottom = InputPoint.y + (OutputRect.bottom - OutputRect.top);

        InputObj = psoSrc;
    }
    else
    {
        InputPoint.x = InputPoint.y = 0;
        InputRect.left = 0;
        InputRect.right = prclTrg->right - prclTrg->left;
        InputRect.top = 0;
        InputRect.bottom = prclTrg->bottom - prclTrg->top;
    }

    if (NULL != pco)
    {
        if (OutputRect.left < pco->rclBounds.left)
        {
            InputRect.left += pco->rclBounds.left - OutputRect.left;
            InputPoint.x += pco->rclBounds.left - OutputRect.left;
            MaskPoint.x += pco->rclBounds.left - OutputRect.left;
            OutputRect.left = pco->rclBounds.left;
        }
        if (pco->rclBounds.right < OutputRect.right)
        {
            InputRect.right -=  OutputRect.right - pco->rclBounds.right;
            OutputRect.right = pco->rclBounds.right;
        }
        if (OutputRect.top < pco->rclBounds.top)
        {
            InputRect.top += pco->rclBounds.top - OutputRect.top;
            InputPoint.y += pco->rclBounds.top - OutputRect.top;
            MaskPoint.y += pco->rclBounds.top - OutputRect.top;
            OutputRect.top = pco->rclBounds.top;
        }
        if (pco->rclBounds.bottom < OutputRect.bottom)
        {
            InputRect.bottom -=  OutputRect.bottom - pco->rclBounds.bottom;
            OutputRect.bottom = pco->rclBounds.bottom;
        }
    }

    /* Check for degenerate case: if height or width of OutputRect is 0 pixels
       there's nothing to do */
    if (OutputRect.right <= OutputRect.left ||
            OutputRect.bottom <= OutputRect.top)
    {
        return TRUE;
    }

    OutputObj = psoTrg;

    if (pptlBrush)
    {
        AdjustedBrushOrigin.x = pptlBrush->x;
        AdjustedBrushOrigin.y = pptlBrush->y;
    }
    else
    {
        AdjustedBrushOrigin.x = 0;
        AdjustedBrushOrigin.y = 0;
    }

    /* Determine clipping type */
    if (pco == (CLIPOBJ *) NULL)
    {
        clippingType = DC_TRIVIAL;
    }
    else
    {
        clippingType = pco->iDComplexity;
    }

    /* Check if we need a mask but have no mask surface */
    if (UsesMask && (psoMask == NULL))
    {
        /* Check if the BRUSHOBJ can provide the mask */
        psoMask = BRUSHOBJ_psoMask(pbo);
        if (psoMask == NULL)
        {
            /* We have no mask, assume the mask is all foreground */
            rop4 = (rop4 & 0xFF) | ((rop4 & 0xFF) << 8);
            UsesMask = FALSE;
        }
    }

    /* A driver may hand back an operation on a surface that it manages itself.
       Work on copies of the affected areas then; DrvCopyBits moves the bits. */
    if (UsesSource && IntEngHasNoBits(psoSrc))
    {
        if (!IntEngEnter(&EnterLeaveSource, psoSrc, &InputRect, TRUE, &Pt, &InputObj))
            return FALSE;

        bCopiedSource = TRUE;
        InputPoint.x += Pt.x;
        InputPoint.y += Pt.y;
    }
    else if (UsesSource)
    {
        IntEngSynchronizeSurface(InputObj, &InputRect);
    }

    if (IntEngHasNoBits(psoTrg))
    {
        if (!IntEngEnter(&EnterLeaveDest, psoTrg, &OutputRect, FALSE, &ptlOutput, &OutputObj))
        {
            if (bCopiedSource)
                IntEngLeave(&EnterLeaveSource);
            return FALSE;
        }

        bCopiedDest = TRUE;
        AdjustedBrushOrigin.x += ptlOutput.x;
        AdjustedBrushOrigin.y += ptlOutput.y;
    }
    else
    {
        IntEngSynchronizeSurface(OutputObj, &OutputRect);
    }

    if (UsesMask)
        IntEngSynchronizeSurface(psoMask, NULL);

    if (UsesMask)
    {
        BltRectFunc = BltMask;
    }
    else if ((rop4 & 0xFF) == R3_OPINDEX_PATCOPY)
    {
        if (pbo && pbo->iSolidColor == 0xFFFFFFFF)
            BltRectFunc = CallDibBitBlt;
        else
            BltRectFunc = BltPatCopy;
    }
    else
    {
        BltRectFunc = CallDibBitBlt;
    }


    switch (clippingType)
    {
        case DC_TRIVIAL:
            /* Fix up OutputRect here */
            RECTL_vOffsetRect(&OutputRect, ptlOutput.x, ptlOutput.y);
            if (bLeftToRight)
            {
                lTmp = OutputRect.left;
                OutputRect.left = OutputRect.right;
                OutputRect.right = lTmp;
            }

            if (bTopToBottom)
            {
                lTmp = OutputRect.top;
                OutputRect.top = OutputRect.bottom;
                OutputRect.bottom = lTmp;
            }

            Ret = (*BltRectFunc)(OutputObj,
                                 InputObj,
                                 psoMask,
                                 pxlo,
                                 &OutputRect,
                                 &InputPoint,
                                 pptlMask ? &MaskPoint : NULL,
                                 pbo,
                                 &AdjustedBrushOrigin,
                                 rop4);
            break;
        case DC_RECT:
            /* Clip the blt to the clip rectangle */
            ClipRect.left = pco->rclBounds.left;
            ClipRect.right = pco->rclBounds.right;
            ClipRect.top = pco->rclBounds.top;
            ClipRect.bottom = pco->rclBounds.bottom;
            if (RECTL_bIntersectRect(&CombinedRect, &OutputRect, &ClipRect))
            {
#ifdef _USE_DIBLIB_
                if (BrushOrigin)
                {
                    AdjustedBrushOrigin.x = BrushOrigin->x + CombinedRect.left - OutputRect.left;
                    AdjustedBrushOrigin.y = BrushOrigin->y + CombinedRect.top - OutputRect.top;
                }
#endif
                Pt.x = InputPoint.x + CombinedRect.left - OutputRect.left;
                Pt.y = InputPoint.y + CombinedRect.top - OutputRect.top;
                MaskPt.x = MaskPoint.x + CombinedRect.left - OutputRect.left;
                MaskPt.y = MaskPoint.y + CombinedRect.top - OutputRect.top;
                RECTL_vOffsetRect(&CombinedRect, ptlOutput.x, ptlOutput.y);
                Ret = (*BltRectFunc)(OutputObj,
                                     InputObj,
                                     psoMask,
                                     pxlo,
                                     &CombinedRect,
                                     &Pt,
                                     pptlMask ? &MaskPt : NULL,
                                     pbo,
                                     &AdjustedBrushOrigin,
                                     rop4);
            }
            break;
        case DC_COMPLEX:
            Ret = TRUE;
            if (OutputObj == InputObj)
            {
                if (OutputRect.top < InputPoint.y)
                {
                    Direction = OutputRect.left < InputPoint.x ?
                                CD_RIGHTDOWN : CD_LEFTDOWN;
                }
                else
                {
                    Direction = OutputRect.left < InputPoint.x ?
                                CD_RIGHTUP : CD_LEFTUP;
                }
            }
            else
            {
                Direction = CD_ANY;
            }
            CLIPOBJ_cEnumStart(pco, FALSE, CT_RECTANGLES, Direction, 0);
            do
            {
                EnumMore = CLIPOBJ_bEnum(pco, sizeof(RectEnum),
                                         (PVOID) &RectEnum);

                for (i = 0; i < RectEnum.c; i++)
                {
                    ClipRect.left = RectEnum.arcl[i].left;
                    ClipRect.right = RectEnum.arcl[i].right;
                    ClipRect.top = RectEnum.arcl[i].top;
                    ClipRect.bottom = RectEnum.arcl[i].bottom;
                    if (RECTL_bIntersectRect(&CombinedRect, &OutputRect, &ClipRect))
                    {
#ifdef _USE_DIBLIB_
                        if (BrushOrigin)
                        {
                            AdjustedBrushOrigin.x = BrushOrigin->x + CombinedRect.left - OutputRect.left;
                            AdjustedBrushOrigin.y = BrushOrigin->y + CombinedRect.top - OutputRect.top;
                        }
#endif
                        Pt.x = InputPoint.x + CombinedRect.left - OutputRect.left;
                        Pt.y = InputPoint.y + CombinedRect.top - OutputRect.top;
                        MaskPt.x = MaskPoint.x + CombinedRect.left - OutputRect.left;
                        MaskPt.y = MaskPoint.y + CombinedRect.top - OutputRect.top;
                        RECTL_vOffsetRect(&CombinedRect, ptlOutput.x, ptlOutput.y);
                        Ret = (*BltRectFunc)(OutputObj,
                                             InputObj,
                                             psoMask,
                                             pxlo,
                                             &CombinedRect,
                                             &Pt,
                                             pptlMask ? &MaskPt : NULL,
                                             pbo,
                                             &AdjustedBrushOrigin,
                                             rop4) && Ret;
                    }
                }
            }
            while (EnumMore);
            break;
    }

    if (bCopiedDest)
        Ret = IntEngLeave(&EnterLeaveDest) && Ret;
    if (bCopiedSource)
        IntEngLeave(&EnterLeaveSource);

    return Ret;
}

BOOL APIENTRY
IntEngBitBlt(
    SURFOBJ *psoTrg,
    SURFOBJ *psoSrc,
    SURFOBJ *psoMask,
    CLIPOBJ *pco,
    XLATEOBJ *pxlo,
    RECTL *prclTrg,
    POINTL *pptlSrc,
    POINTL *pptlMask,
    BRUSHOBJ *pbo,
    POINTL *pptlBrush,
    ROP4 Rop4)
{
    SURFACE *psurfTrg;
    SURFACE *psurfSrc = NULL;
    BOOL bResult;
    RECTL rclClipped;
    RECTL rclSrc;
    RECTL rclSrcClipped;
    POINTL ptlBrush;
    POINTL ptlMask;
    PFN_DrvBitBlt pfnBitBlt;
    LONG lTmp;
    BOOLEAN bTopToBottom, bLeftToRight;

    /* Sanity checks */
    ASSERT(IS_VALID_ROP4(Rop4));
    ASSERT(psoTrg);

    psurfTrg = CONTAINING_RECORD(psoTrg, SURFACE, SurfObj);

    bLeftToRight = prclTrg->left > prclTrg->right;
    bTopToBottom = prclTrg->top > prclTrg->bottom;

    /* Get the target rect and make it well ordered */
    rclClipped = *prclTrg;
    RECTL_vMakeWellOrdered(&rclClipped);

    /* Clip the target rect against the bounds of the target surface */
    if (!RECTL_bClipRectBySize(&rclClipped, &rclClipped, &psoTrg->sizlBitmap))
    {
        /* Nothing left */
        return TRUE;
    }

    if (pco)
    {
        /* Clip target rect against the bounds of the clipping region */
        if (!RECTL_bIntersectRect(&rclClipped, &rclClipped, &pco->rclBounds))
        {
            /* Nothing left */
            return TRUE;
        }

        /* Don't pass a clipobj with only a single rect */
        if (pco->iDComplexity == DC_RECT)
            pco = NULL;
    }
    else
        pco = (CLIPOBJ *)&gxcoTrivial;

    if (ROP4_USES_SOURCE(Rop4))
    {
        ASSERT(psoSrc);
        psurfSrc = CONTAINING_RECORD(psoSrc, SURFACE, SurfObj);

        /* Calculate source rect */
        rclSrc.left = pptlSrc->x + rclClipped.left - prclTrg->left;
        rclSrc.top = pptlSrc->y + rclClipped.top - prclTrg->top;
        rclSrc.right = rclSrc.left + rclClipped.right - rclClipped.left;
        rclSrc.bottom = rclSrc.top + rclClipped.bottom - rclClipped.top;

        /* Clip the source rect against the size of the source surface */
        if (!RECTL_bClipRectBySize(&rclSrcClipped, &rclSrc, &psoSrc->sizlBitmap))
        {
            /* Nothing left */
            return TRUE;
        }

        /* Fix up target rect */
        rclClipped.left += (rclSrcClipped.left - rclSrc.left);
        rclClipped.top += (rclSrcClipped.top - rclSrc.top);
        rclClipped.right -= (rclSrc.right - rclSrcClipped.right);
        rclClipped.bottom -= (rclSrc.bottom - rclSrcClipped.bottom);

        pptlSrc = (PPOINTL)&rclSrcClipped;
    }
    else
    {
        psoSrc = NULL;
        psurfSrc = NULL;
    }

    if (pptlMask)
    {
        ptlMask.x = pptlMask->x + rclClipped.left - prclTrg->left;
        ptlMask.y = pptlMask->y + rclClipped.top - prclTrg->top;
    }

    if (pptlBrush)
    {
#ifdef _USE_DIBLIB_
        ptlBrush.x = pptlBrush->x + rclClipped.left - prclTrg->left;
        ptlBrush.y = pptlBrush->y + rclClipped.top - prclTrg->top;
#else
        ptlBrush = *pptlBrush;
#endif
    }

    /* Is the target surface device managed? */
    if (psurfTrg->flags & HOOK_BITBLT)
    {
        /* Is the source a different device managed surface? */
        if (psoSrc && psoSrc->hdev != psoTrg->hdev && psurfSrc->flags & HOOK_BITBLT)
        {
            DPRINT1("Need to copy to standard bitmap format!\n");
            ASSERT(FALSE);
        }

        pfnBitBlt = GDIDEVFUNCS(psoTrg).BitBlt;
    }

    /* Is the source surface device managed? */
    else if (psoSrc && psurfSrc->flags & HOOK_BITBLT)
    {
        pfnBitBlt = GDIDEVFUNCS(psoSrc).BitBlt;
    }
    else
    {
        pfnBitBlt = EngBitBlt;
    }

    /* rclClipped needs to be modified in accordance with flips here */
    if (bLeftToRight)
    {
        lTmp = rclClipped.left;
        rclClipped.left = rclClipped.right;
        rclClipped.right = lTmp;
    }

    if (bTopToBottom)
    {
        lTmp = rclClipped.top;
        rclClipped.top = rclClipped.bottom;
        rclClipped.bottom = lTmp;
    }

    DPRINT("About to call EngBitBlt: rclClipped: (%d,%d)-(%d,%d)\n",
           rclClipped.left, rclClipped.top, rclClipped.right, rclClipped.bottom);

    bResult = pfnBitBlt(psoTrg,
                        psoSrc,
                        psoMask,
                        pco,
                        pxlo,
                        &rclClipped,
                        pptlSrc,
                        pptlMask ? &ptlMask : NULL,
                        pbo,
                        pptlBrush ? &ptlBrush : NULL,
                        Rop4);

    // FIXME: cleanup temp surface!

    return bResult;
}

#endif // !_USE_DIBLIB_

/**** REACTOS FONT RENDERING CODE *********************************************/

#define TEXT_GAMMA_MIN          1000
#define TEXT_GAMMA_MAX          2200
#define TEXT_GAMMA_FIXED_SHIFT  20
#define TEXT_GAMMA_FIXED_ONE    (1UL << TEXT_GAMMA_FIXED_SHIFT)

static ULONG gulTextGammaContrast = MAXULONG;
static USHORT gausTextLinear[256];
static BYTE gajTextDelinear[1025];

/* The only 8-bpp caller holds the FreeType lock, serializing table rebuilds. */

static ULONG
TextIntegerSquareRoot(ULONGLONG Value)
{
    ULONGLONG Bit = (ULONGLONG)1 << 62;
    ULONGLONG Result = 0;

    while (Bit > Value)
        Bit >>= 2;

    while (Bit != 0)
    {
        if (Value >= Result + Bit)
        {
            Value -= Result + Bit;
            Result = (Result >> 1) + Bit;
        }
        else
        {
            Result >>= 1;
        }
        Bit >>= 2;
    }

    return (ULONG)Result;
}

static inline ULONG
TextMultiplyFixed(ULONG First, ULONG Second)
{
    return (ULONG)(((ULONGLONG)First * Second + (TEXT_GAMMA_FIXED_ONE / 2)) >>
                   TEXT_GAMMA_FIXED_SHIFT);
}

static ULONG
TextPowerFixed(BYTE Value, ULONG Contrast)
{
    ULONG Base, Result, Extra, Fraction, Root, Bit;

    if (Value == 0)
        return 0;
    if (Value == 0xFF)
        return TEXT_GAMMA_FIXED_ONE;

    Base = ((ULONG)Value * TEXT_GAMMA_FIXED_ONE + 127) / 255;
    Result = Base;
    Extra = Contrast - 1000;

    if (Extra >= 1000)
    {
        Result = TextMultiplyFixed(Result, Base);
        Extra -= 1000;
    }

    if (Extra == 0)
        return Result;

    /* Apply the fractional exponent as successive square roots of Base. */
    Fraction = (Extra * 0x10000UL + 500) / 1000;
    Root = Base;
    for (Bit = 0x8000; Bit != 0; Bit >>= 1)
    {
        Root = TextIntegerSquareRoot((ULONGLONG)Root << TEXT_GAMMA_FIXED_SHIFT);
        if (Fraction & Bit)
            Result = TextMultiplyFixed(Result, Root);
    }

    return Result;
}

static VOID
BuildTextGammaTables(ULONG Contrast)
{
    ULONG i, Encoded = 0;

    for (i = 0; i < _countof(gausTextLinear); ++i)
    {
        ULONG Fixed = TextPowerFixed((BYTE)i, Contrast);
        gausTextLinear[i] = (USHORT)(((ULONGLONG)Fixed * 65535 +
                                      (TEXT_GAMMA_FIXED_ONE / 2)) >>
                                     TEXT_GAMMA_FIXED_SHIFT);
    }

    for (i = 0; i < _countof(gajTextDelinear); ++i)
    {
        ULONG Target = min(i << 6, 65535UL);

        while (Encoded < 255)
        {
            ULONG CurrentDistance, NextDistance;

            CurrentDistance = (gausTextLinear[Encoded] > Target) ?
                gausTextLinear[Encoded] - Target : Target - gausTextLinear[Encoded];
            NextDistance = (gausTextLinear[Encoded + 1] > Target) ?
                gausTextLinear[Encoded + 1] - Target : Target - gausTextLinear[Encoded + 1];
            if (NextDistance > CurrentDistance)
                break;
            ++Encoded;
        }
        gajTextDelinear[i] = (BYTE)Encoded;
    }

    gulTextGammaContrast = Contrast;
}

static inline VOID
EnsureTextGammaTables(VOID)
{
    ULONG Contrast = min(max(gspv.uiFontSmoothingContrast, TEXT_GAMMA_MIN), TEXT_GAMMA_MAX);

    if (Contrast != gulTextGammaContrast)
        BuildTextGammaTables(Contrast);
}

static inline BYTE
TextDelinearize(ULONG Linear)
{
    ULONG Index = (Linear + 32) >> 6;

    return gajTextDelinear[min(Index, 1024UL)];
}

static inline BYTE
TextBlendChannel(BYTE Background, BYTE Foreground, USHORT LinearForeground, BYTE Alpha)
{
    LONG Difference, Linear;

    if (Alpha == 0)
        return Background;
    if (Alpha == 0xFF)
        return Foreground;

    Difference = (LONG)LinearForeground - gausTextLinear[Background];
    Linear = gausTextLinear[Background] + ((LONG)Alpha * Difference) / 255;
    return TextDelinearize((ULONG)Linear);
}

typedef enum _TEXT_BLEND_MODE
{
    TextBlendAlpha,
    TextBlendStandard,
    TextBlendSubpixel
} TEXT_BLEND_MODE;

/* Per-run invariants of the text blend loops, hoisted out of the
   per-pixel path */
typedef struct _TEXT_BLEND_CONTEXT
{
    SURFOBJ *psoDest;
    XLATEOBJ *pxloRGB2Dest;
    XLATEOBJ *pxloBrush;
    ULONG ulSolidColor;                 /* brush in destination format */
    BYTE FgRed, FgGreen, FgBlue;        /* brush channels in RGB */
    USHORT LinFgRed, LinFgGreen, LinFgBlue;
    TEXT_BLEND_MODE Mode;
    PTEXT_BLEND_CACHE Cache;
} TEXT_BLEND_CONTEXT, *PTEXT_BLEND_CONTEXT;

static VOID
TextBlendInit(
    PTEXT_BLEND_CONTEXT Blend,
    SURFOBJ *psoDest,
    XLATEOBJ *pxloRGB2Dest,
    XLATEOBJ *pxloBrush,
    BRUSHOBJ *pbo,
    TEXT_BLEND_MODE Mode,
    PTEXT_BLEND_CACHE Cache)
{
    ULONG BrushColor;

    Blend->psoDest = psoDest;
    Blend->pxloRGB2Dest = pxloRGB2Dest;
    Blend->pxloBrush = pxloBrush;
    Blend->ulSolidColor = pbo ? pbo->iSolidColor : 0;

    BrushColor = XLATEOBJ_iXlate(pxloBrush, Blend->ulSolidColor);
    Blend->FgRed = GetRValue(BrushColor);
    Blend->FgGreen = GetGValue(BrushColor);
    Blend->FgBlue = GetBValue(BrushColor);
    Blend->LinFgRed = gausTextLinear[Blend->FgRed];
    Blend->LinFgGreen = gausTextLinear[Blend->FgGreen];
    Blend->LinFgBlue = gausTextLinear[Blend->FgBlue];
    Blend->Mode = Mode;
    Blend->Cache = NULL;

    /* The colors of a format above 8 bpp follow from its three channel masks */
    if (Cache != NULL && psoDest->iBitmapFormat > BMF_8BPP)
    {
        ULONG aulKey[_countof(Cache->aulKey)];

        aulKey[0] = psoDest->iBitmapFormat | ((ULONG)Mode << 8) | (1UL << 16);
        aulKey[1] = Blend->ulSolidColor;
        aulKey[2] = BrushColor;
        aulKey[3] = gulTextGammaContrast;
        aulKey[4] = XLATEOBJ_iXlate(pxloRGB2Dest, RGB(0xFF, 0, 0));
        aulKey[5] = XLATEOBJ_iXlate(pxloRGB2Dest, RGB(0, 0xFF, 0));
        aulKey[6] = XLATEOBJ_iXlate(pxloRGB2Dest, RGB(0, 0, 0xFF));
        if (!RtlEqualMemory(Cache->aulKey, aulKey, sizeof(aulKey)))
        {
            RtlZeroMemory(Cache->aEntry, sizeof(Cache->aEntry));
            RtlCopyMemory(Cache->aulKey, aulKey, sizeof(aulKey));
        }
        Blend->Cache = Cache;
    }
}

static const BYTE gajTextRamp[17] =
{
    0x00, 0x4d, 0x68, 0x7c, 0x8c, 0x9a, 0xa7, 0xb2, 0xbd,
    0xc7, 0xd0, 0xd9, 0xe1, 0xe9, 0xf0, 0xf8, 0xff
};

static inline BYTE
TextRampChannel(BYTE Background, BYTE Foreground, ULONG Level)
{
    ULONG Low, High;

    if (Background == Foreground)
        return Background;

    if (Background > Foreground)
    {
        High = gajTextRamp[16 - Level] + ((0xff - gajTextRamp[16 - Level]) * Foreground) / 0xff;
        return (BYTE)(Foreground + ((Background - Foreground) * (High - Foreground)) / (0xff - Foreground));
    }

    Low = (gajTextRamp[Level] * Foreground) / 0xff;
    return (BYTE)(Foreground - ((Foreground - Background) * (Foreground - Low)) / Foreground);
}

/* Alphas holds the red, green and blue coverage in its low three bytes */
static ULONG
TextBlendColor(
    const TEXT_BLEND_CONTEXT *Blend,
    ULONG Pixel,
    ULONG Alphas)
{
    ULONG Background = XLATEOBJ_iXlate(Blend->pxloBrush, Pixel), NewColor;

    if (Blend->Mode == TextBlendStandard)
    {
        ULONG Level = Alphas & 0xFF;

        ASSERT(Level > 1 && Level < 16);
        NewColor = RGB(TextRampChannel(GetRValue(Background), Blend->FgRed, Level),
                       TextRampChannel(GetGValue(Background), Blend->FgGreen, Level),
                       TextRampChannel(GetBValue(Background), Blend->FgBlue, Level));
    }
    else
    {
        NewColor = RGB(TextBlendChannel(GetRValue(Background), Blend->FgRed, Blend->LinFgRed, (BYTE)Alphas),
                       TextBlendChannel(GetGValue(Background), Blend->FgGreen, Blend->LinFgGreen, (BYTE)(Alphas >> 8)),
                       TextBlendChannel(GetBValue(Background), Blend->FgBlue, Blend->LinFgBlue, (BYTE)(Alphas >> 16)));
    }

    return XLATEOBJ_iXlate(Blend->pxloRGB2Dest, NewColor);
}

static inline ULONG
TextBlendCached(
    const TEXT_BLEND_CONTEXT *Blend,
    ULONG Pixel,
    ULONG Alphas)
{
    PTEXT_BLEND_CACHE_ENTRY Entry;

    ASSERT(Alphas != 0);
    if (Blend->Cache == NULL)
        return TextBlendColor(Blend, Pixel, Alphas);

    Entry = &Blend->Cache->aEntry[(Alphas ^ (Alphas >> 5) ^ (Alphas >> 13) ^ Pixel ^ (Pixel >> 11)) %
                                  TEXT_BLEND_CACHE_SIZE];
    if (Entry->Alphas != Alphas || Entry->Pixel != Pixel)
    {
        Entry->Color = TextBlendColor(Blend, Pixel, Alphas);
        Entry->Pixel = Pixel;
        Entry->Alphas = Alphas;
    }
    return Entry->Color;
}

/* The coverage of the next mask pixel as TextBlendColor takes it, 0 for none and MAXULONG for all */
static inline ULONG
TextMaskAlphas(
    const TEXT_BLEND_CONTEXT *Blend,
    const BYTE *pjMask)
{
    ULONG Alphas;

    if (Blend->Mode == TextBlendSubpixel)
    {
        Alphas = pjMask[0] | (pjMask[1] << 8) | (pjMask[2] << 16);
        if (Alphas == 0)
            return 0;
        if (Alphas == 0xFFFFFF)
            return MAXULONG;
        if (Blend->psoDest->iBitmapFormat <= BMF_8BPP)
            Alphas = ((pjMask[0] + pjMask[1] + pjMask[2] + 1) / 3) * 0x010101;
        return Alphas;
    }

    if (Blend->Mode == TextBlendStandard)
    {
        Alphas = (pjMask[0] * 16 + 128) / 256;
        return Alphas >= 16 ? MAXULONG : (Alphas > 1 ? Alphas : 0);
    }

    return pjMask[0] == 0xFF ? MAXULONG : pjMask[0] * 0x010101;
}

static VOID
TextBlendMask(
    const TEXT_BLEND_CONTEXT *Blend,
    const RECTL *prclDest,
    const BYTE *pjMask,
    LONG lMaskDelta)
{
    SURFOBJ *psoDest = Blend->psoDest;
    const LONG MaskStep = (Blend->Mode == TextBlendSubpixel) ? 3 : 1;
    PFN_DIB_GetPixel pfnGetPixel = DibFunctionsForBitmapFormat[psoDest->iBitmapFormat].DIB_GetPixel;
    PFN_DIB_PutPixel pfnPutPixel = DibFunctionsForBitmapFormat[psoDest->iBitmapFormat].DIB_PutPixel;
    LONG x, y;

    for (y = prclDest->top; y < prclDest->bottom; y++, pjMask += lMaskDelta)
    {
        const BYTE *pjPixel = pjMask;

        if (psoDest->iBitmapFormat == BMF_32BPP)
        {
            PULONG pulRow = (PULONG)((PBYTE)psoDest->pvScan0 + (LONG_PTR)y * psoDest->lDelta);

            for (x = prclDest->left; x < prclDest->right; x++, pjPixel += MaskStep)
            {
                ULONG Alphas = TextMaskAlphas(Blend, pjPixel);

                if (Alphas == MAXULONG)
                    pulRow[x] = Blend->ulSolidColor;
                else if (Alphas != 0)
                    pulRow[x] = TextBlendCached(Blend, pulRow[x], Alphas);
            }
            continue;
        }

        for (x = prclDest->left; x < prclDest->right; x++, pjPixel += MaskStep)
        {
            ULONG Alphas = TextMaskAlphas(Blend, pjPixel);

            if (Alphas == MAXULONG)
                pfnPutPixel(psoDest, x, y, Blend->ulSolidColor);
            else if (Alphas != 0)
                pfnPutPixel(psoDest, x, y, TextBlendCached(Blend, pfnGetPixel(psoDest, x, y), Alphas));
        }
    }
}

/* Draws the parts of the glyphs inside prclClip, both relative to the target of the blend */
static VOID
TextBlendGlyphs(
    const TEXT_BLEND_CONTEXT *Blend,
    const ENG_GLYPH_MASK *pGlyphs,
    ULONG cGlyphs,
    const POINTL *pptlOffset,
    const RECTL *prclClip)
{
    const LONG MaskStep = (Blend->Mode == TextBlendSubpixel) ? 3 : 1;
    ULONG i;

    for (i = 0; i < cGlyphs; i++)
    {
        RECTL rclGlyph = pGlyphs[i].rclDest, rclPart;

        RECTL_vOffsetRect(&rclGlyph, pptlOffset->x, pptlOffset->y);
        if (!RECTL_bIntersectRect(&rclPart, &rclGlyph, prclClip))
            continue;

        TextBlendMask(Blend,
                      &rclPart,
                      pGlyphs[i].pjMask + (LONG_PTR)(rclPart.top - rclGlyph.top) * pGlyphs[i].lDelta +
                          (rclPart.left - rclGlyph.left) * MaskStep,
                      pGlyphs[i].lDelta);
    }
}

/*
 * Paints glyphs with a brush through their 8 bpp coverage masks. A device managed
 * surface is read and written once for all of them.
 */
BOOL
APIENTRY
IntEngMaskBltGlyphs(
    _Inout_ SURFOBJ *psoDest,
    _In_reads_(cGlyphs) const ENG_GLYPH_MASK *pGlyphs,
    _In_ ULONG cGlyphs,
    _In_opt_ CLIPOBJ *pco,
    _In_ XLATEOBJ *pxloDest,
    _In_ XLATEOBJ *pxloSource,
    _In_ BRUSHOBJ *pbo,
    _In_ BOOL bSubpixel,
    _In_ BOOL bStandardSmoothing,
    _Inout_opt_ PTEXT_BLEND_CACHE Cache)
{
    TEXT_BLEND_MODE Mode = bSubpixel ? TextBlendSubpixel : (bStandardSmoothing ? TextBlendStandard : TextBlendAlpha);
    TEXT_BLEND_CONTEXT Blend;
    RECTL rclBounds, rclTemp, rclUnknown;
    POINTL ptlOffset = { 0, 0 };
    PSURFACE psurfTemp, psurfDest;
    INTENG_ENTER_LEAVE EnterLeave;
    POINTL ptlTranslate;
    SURFOBJ *psoOutput;
    RECT_ENUM RectEnum;
    BOOL bRet, bMore;
    ULONG i;

    ASSERT(psoDest != NULL);
    ASSERT(pGlyphs != NULL);
    ASSERT(cGlyphs != 0);

    rclBounds = pGlyphs[0].rclDest;
    for (i = 0; i < cGlyphs; i++)
    {
        ASSERT(pGlyphs[i].pjMask != NULL);
        ASSERT(pGlyphs[i].rclDest.left < pGlyphs[i].rclDest.right);
        ASSERT(pGlyphs[i].rclDest.top < pGlyphs[i].rclDest.bottom);
        rclBounds.left = min(rclBounds.left, pGlyphs[i].rclDest.left);
        rclBounds.top = min(rclBounds.top, pGlyphs[i].rclDest.top);
        rclBounds.right = max(rclBounds.right, pGlyphs[i].rclDest.right);
        rclBounds.bottom = max(rclBounds.bottom, pGlyphs[i].rclDest.bottom);
    }

    /* Clip against the bounds of the clipping region so we won't try to write
     * outside the surface */
    if (pco != NULL && !RECTL_bIntersectRect(&rclBounds, &rclBounds, &pco->rclBounds))
        return TRUE;

    EnsureTextGammaTables();

    /* Check if the target surface is device managed */
    if (psoDest->iType != STYPE_BITMAP)
    {
        rclTemp.left = 0;
        rclTemp.top = 0;
        rclTemp.right = rclBounds.right - rclBounds.left;
        rclTemp.bottom = rclBounds.bottom - rclBounds.top;
        ptlOffset.x = -rclBounds.left;
        ptlOffset.y = -rclBounds.top;

        /* Allocate a temporary surface */
        psurfTemp = SURFACE_AllocSurface(STYPE_BITMAP, rclTemp.right, rclTemp.bottom, psoDest->iBitmapFormat,
                                         0, 0, 0, NULL);
        if (psurfTemp == NULL)
            return FALSE;

        psurfDest = CONTAINING_RECORD(psoDest, SURFACE, SurfObj);
        rclUnknown = rclBounds;
        bRet = psurfDest->pSolid != NULL &&
               SOLID_bFillKnown(psurfDest, pco, &rclBounds, &psurfTemp->SurfObj, &rclUnknown);
        if (!bRet)
        {
            RECTL rclRead = rclUnknown;

            RECTL_vOffsetRect(&rclRead, ptlOffset.x, ptlOffset.y);
            bRet = EngCopyBits(&psurfTemp->SurfObj, psoDest, NULL, NULL, &rclRead, (PPOINTL)&rclUnknown);
        }
        if (bRet)
        {
            if (psurfDest->pSolid != NULL)
                SOLID_vForget(psurfDest, &rclBounds);
            TextBlendInit(&Blend, &psurfTemp->SurfObj, pxloDest, pxloSource, pbo, Mode, Cache);
            TextBlendGlyphs(&Blend, pGlyphs, cGlyphs, &ptlOffset, &rclTemp);
            bRet = EngCopyBits(psoDest, &psurfTemp->SurfObj, pco, NULL, &rclBounds, (PPOINTL)&rclTemp);
        }

        GDIOBJ_vDeleteObject(&psurfTemp->BaseObject);
        return bRet;
    }

    if (!IntEngEnter(&EnterLeave, psoDest, &rclBounds, FALSE, &ptlTranslate, &psoOutput))
        return FALSE;
    ASSERT(psoOutput == psoDest);

    TextBlendInit(&Blend, psoDest, pxloDest, pxloSource, pbo, Mode, Cache);
    if (pco == NULL || pco->iDComplexity != DC_COMPLEX)
    {
        TextBlendGlyphs(&Blend, pGlyphs, cGlyphs, &ptlOffset, &rclBounds);
        return IntEngLeave(&EnterLeave);
    }

    CLIPOBJ_cEnumStart(pco, FALSE, CT_RECTANGLES, CD_ANY, 0);
    do
    {
        bMore = CLIPOBJ_bEnum(pco, sizeof(RectEnum), (PVOID)&RectEnum);
        for (i = 0; i < RectEnum.c; i++)
        {
            RECTL rclPart;

            if (RECTL_bIntersectRect(&rclPart, &rclBounds, &RectEnum.arcl[i]))
                TextBlendGlyphs(&Blend, pGlyphs, cGlyphs, &ptlOffset, &rclPart);
        }
    }
    while (bMore);

    return IntEngLeave(&EnterLeave);
}

BOOL
APIENTRY
IntEngMaskBlt(
    _Inout_ SURFOBJ *psoDest,
    _In_ SURFOBJ *psoMask,
    _In_ CLIPOBJ *pco,
    _In_ XLATEOBJ *pxloDest,
    _In_ XLATEOBJ *pxloSource,
    _In_ RECTL *prclDest,
    _In_ POINTL *pptlMask,
    _In_ BRUSHOBJ *pbo,
    _In_ POINTL *pptlBrushOrg,
    _In_ BOOL bSubpixel,
    _In_ BOOL bStandardSmoothing)
{
    ENG_GLYPH_MASK Glyph;

    ASSERT(psoDest);
    ASSERT(psoMask);

    /* Is this a 1 BPP mask? */
    if (psoMask->iBitmapFormat == BMF_1BPP)
    {
        /* Use IntEngBitBlt with an appropriate ROP4 */
        return IntEngBitBlt(psoDest,
                            NULL,
                            psoMask,
                            pco,
                            pxloDest,
                            prclDest,
                            NULL,
                            pptlMask,
                            pbo,
                            pptlBrushOrg,
                            ROP4_MASKPAINT);
    }

    ASSERT(psoMask->iBitmapFormat == BMF_8BPP);

    if (prclDest->left >= prclDest->right || prclDest->top >= prclDest->bottom)
        return TRUE;

    Glyph.pjMask = (const BYTE *)psoMask->pvScan0;
    if (pptlMask)
        Glyph.pjMask += (LONG_PTR)pptlMask->y * psoMask->lDelta + pptlMask->x * (bSubpixel ? 3 : 1);
    Glyph.lDelta = psoMask->lDelta;
    Glyph.rclDest = *prclDest;

    return IntEngMaskBltGlyphs(psoDest, &Glyph, 1, pco, pxloDest, pxloSource, pbo, bSubpixel, bStandardSmoothing, NULL);
}

/* EOF */
