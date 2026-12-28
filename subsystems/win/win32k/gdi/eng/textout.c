/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Glyph strings for DrvTextOut and the EngTextOut fallback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "textobj.h"

#define NDEBUG
#include <debug.h>

#define ESTROBJ_MIN_BITS 1024
#define ESTROBJ_MIX_COPYPEN ((MIX)((R2_COPYPEN << 8) | R2_COPYPEN))

static
BOOLEAN
EngpReserveGlyphBits(
    _Inout_ PESTROBJ pestro,
    _In_ SIZE_T cj)
{
    PBYTE pjNew;
    SIZE_T cjNew;

    ASSERT(pestro->cjBitsUsed <= pestro->cjBits);

    if (pestro->cjBits - pestro->cjBitsUsed >= cj)
        return TRUE;

    cjNew = max(pestro->cjBits, ESTROBJ_MIN_BITS);
    while (cjNew - pestro->cjBitsUsed < cj)
    {
        if (cjNew > ((SIZE_T)-1) / 2)
            return FALSE;
        cjNew *= 2;
    }

    pjNew = ExAllocatePoolWithTag(PagedPool, cjNew, GDITAG_TEXT);
    if (pjNew == NULL)
        return FALSE;

    if (pestro->cjBitsUsed != 0)
        RtlCopyMemory(pjNew, pestro->pjBits, pestro->cjBitsUsed);
    if (pestro->pjBits != NULL)
        ExFreePoolWithTag(pestro->pjBits, GDITAG_TEXT);

    pestro->pjBits = pjNew;
    pestro->cjBits = cjNew;
    return TRUE;
}

BOOL
NTAPI
ESTROBJ_bInit(
    _Out_ PESTROBJ pestro,
    _In_ ULONG cGlyphsMax,
    _In_ FLONG flFontType,
    _In_ DWORD dwCodePage,
    _In_ SIZE sizLogResPpi)
{
    ASSERT(pestro != NULL);
    ASSERT(cGlyphsMax != 0);
    ASSERT((flFontType & (FO_GRAY16 | FO_NOGRAY16)) != (FO_GRAY16 | FO_NOGRAY16));

    RtlZeroMemory(pestro, sizeof(*pestro));

    if ((SIZE_T)cGlyphsMax > ((SIZE_T)-1) / sizeof(GLYPHDATA))
        return FALSE;

    pestro->pgp = ExAllocatePoolWithTag(PagedPool, cGlyphsMax * sizeof(GLYPHPOS), GDITAG_TEXT);
    if (pestro->pgp == NULL)
        return FALSE;

    pestro->pgd = ExAllocatePoolWithTag(PagedPool, cGlyphsMax * sizeof(GLYPHDATA), GDITAG_TEXT);
    if (pestro->pgd == NULL)
    {
        ExFreePoolWithTag(pestro->pgp, GDITAG_TEXT);
        pestro->pgp = NULL;
        return FALSE;
    }

    pestro->cGlyphsMax = cGlyphsMax;
    pestro->dwCodePage = dwCodePage;
    pestro->StrObj.pgp = pestro->pgp;
    pestro->FontObj.flFontType = flFontType | FO_TYPE_RASTER;
    pestro->FontObj.sizLogResPpi = sizLogResPpi;
    pestro->FontObj.pvProducer = pestro;
    return TRUE;
}

BOOL
NTAPI
ESTROBJ_bAddGlyph(
    _Inout_ PESTROBJ pestro,
    _In_reads_bytes_(lPitch * cy) const BYTE *pjCoverage,
    _In_ LONG lPitch,
    _In_ ULONG cx,
    _In_ ULONG cy,
    _In_ POINTL ptlOrigin,
    _In_ POINTL ptlPosition,
    _In_ POINTQF ptqAdvance)
{
    BOOLEAN bGray16;
    GLYPHBITS *pgb;
    GLYPHDATA *pgd;
    GLYPHPOS *pgp;
    RECTL rclGlyph;
    SIZE_T cj, offset;
    ULONG cjRow, x, y, i;
    const BYTE *pjSrc;
    PBYTE pjDst;

    ASSERT(pestro != NULL);
    ASSERT(!pestro->bFinalized);
    ASSERT(pestro->StrObj.cGlyphs < pestro->cGlyphsMax);
    ASSERT(pjCoverage != NULL);
    ASSERT(cx != 0);
    ASSERT(cy != 0);
    ASSERT(lPitch >= (LONG)cx);

    bGray16 = (pestro->FontObj.flFontType & FO_GRAY16) != 0;
    cj = EngpGlyphBitsSize(cx, cy, bGray16);
    if (!EngpReserveGlyphBits(pestro, cj))
        return FALSE;

    offset = pestro->cjBitsUsed;
    ASSERT((offset % sizeof(DWORD)) == 0);
    pgb = (GLYPHBITS *)(pestro->pjBits + offset);
    pgb->ptlOrigin = ptlOrigin;
    pgb->sizlBitmap.cx = cx;
    pgb->sizlBitmap.cy = cy;
    RtlZeroMemory(pgb->aj, cj - FIELD_OFFSET(GLYPHBITS, aj));

    cjRow = EngpGlyphRowBytes(cx, bGray16);
    for (y = 0; y < cy; y++)
    {
        pjSrc = pjCoverage + (SIZE_T)y * lPitch;
        pjDst = pgb->aj + (SIZE_T)y * cjRow;
        for (x = 0; x < cx; x++)
        {
            if (bGray16)
            {
                BYTE k = (BYTE)((pjSrc[x] * 15 + 127) / 255);

                pjDst[x / 2] |= (x & 1) ? k : (BYTE)(k << 4);
            }
            else if (pjSrc[x] >= 0x80)
            {
                pjDst[x / 8] |= (BYTE)(0x80 >> (x % 8));
            }
        }
    }

    pestro->cjBitsUsed = offset + cj;

    i = pestro->StrObj.cGlyphs;
    pgd = &pestro->pgd[i];
    RtlZeroMemory(pgd, sizeof(*pgd));
    pgd->gdf.pgb = (GLYPHBITS *)offset;
    pgd->hg = i;
    pgd->rclInk.left = ptlOrigin.x;
    pgd->rclInk.top = ptlOrigin.y;
    pgd->rclInk.right = ptlOrigin.x + (LONG)cx;
    pgd->rclInk.bottom = ptlOrigin.y + (LONG)cy;
    pgd->ptqD = ptqAdvance;

    pgp = &pestro->pgp[i];
    pgp->hg = i;
    pgp->pgdf = &pgd->gdf;
    pgp->ptl = ptlPosition;

    rclGlyph.left = ptlPosition.x + ptlOrigin.x;
    rclGlyph.top = ptlPosition.y + ptlOrigin.y;
    rclGlyph.right = rclGlyph.left + (LONG)cx;
    rclGlyph.bottom = rclGlyph.top + (LONG)cy;
    if (i == 0)
    {
        pestro->StrObj.rclBkGround = rclGlyph;
    }
    else
    {
        pestro->StrObj.rclBkGround.left = min(pestro->StrObj.rclBkGround.left, rclGlyph.left);
        pestro->StrObj.rclBkGround.top = min(pestro->StrObj.rclBkGround.top, rclGlyph.top);
        pestro->StrObj.rclBkGround.right = max(pestro->StrObj.rclBkGround.right, rclGlyph.right);
        pestro->StrObj.rclBkGround.bottom = max(pestro->StrObj.rclBkGround.bottom, rclGlyph.bottom);
    }

    pestro->cxMaxBitmap = max(pestro->cxMaxBitmap, cx);
    pestro->cyMaxBitmap = max(pestro->cyMaxBitmap, cy);
    pestro->cjMaxGlyph = max(pestro->cjMaxGlyph, (ULONG)cj);
    pestro->StrObj.cGlyphs = i + 1;
    return TRUE;
}

BOOL
NTAPI
ESTROBJ_bAddGlyphPart(
    _Inout_ PESTROBJ pestro,
    _In_reads_bytes_(lPitch * cy) const BYTE *pjCoverage,
    _In_ LONG lPitch,
    _In_ ULONG cx,
    _In_ ULONG cy,
    _In_ const RECTL *prclPart,
    _In_ POINTL ptlOrigin,
    _In_ POINTL ptlPosition,
    _In_ POINTQF ptqAdvance)
{
    ASSERT(pjCoverage != NULL);
    ASSERT(prclPart != NULL);
    ASSERT(prclPart->left >= 0);
    ASSERT(prclPart->top >= 0);
    ASSERT(prclPart->left < prclPart->right);
    ASSERT(prclPart->top < prclPart->bottom);
    ASSERT((ULONG)prclPart->right <= cx);
    ASSERT((ULONG)prclPart->bottom <= cy);
    ASSERT(lPitch >= (LONG)cx);

    ptlOrigin.x += prclPart->left;
    ptlOrigin.y += prclPart->top;
    return ESTROBJ_bAddGlyph(pestro,
                             pjCoverage + (SIZE_T)prclPart->top * lPitch + prclPart->left,
                             lPitch,
                             prclPart->right - prclPart->left,
                             prclPart->bottom - prclPart->top,
                             ptlOrigin,
                             ptlPosition,
                             ptqAdvance);
}

VOID
NTAPI
ESTROBJ_vFinalize(
    _Inout_ PESTROBJ pestro)
{
    ULONG i;

    ASSERT(pestro != NULL);
    ASSERT(!pestro->bFinalized);
    ASSERT(pestro->StrObj.cGlyphs <= pestro->cGlyphsMax);
    ASSERT(pestro->StrObj.pgp == pestro->pgp);

    for (i = 0; i < pestro->StrObj.cGlyphs; i++)
    {
        SIZE_T offset = (SIZE_T)pestro->pgd[i].gdf.pgb;

        ASSERT(offset < pestro->cjBitsUsed);
        pestro->pgd[i].gdf.pgb = (GLYPHBITS *)(pestro->pjBits + offset);
        ASSERT(pestro->pgp[i].pgdf == &pestro->pgd[i].gdf);
    }

    pestro->FontObj.cxMax = pestro->cxMaxBitmap;
    pestro->bEnumerated = FALSE;
    pestro->bFinalized = TRUE;
}

VOID
NTAPI
ESTROBJ_vCleanup(
    _Inout_ PESTROBJ pestro)
{
    ASSERT(pestro != NULL);
    ASSERT(pestro->FontObj.pvConsumer == NULL);

    if (pestro->pjBits != NULL)
        ExFreePoolWithTag(pestro->pjBits, GDITAG_TEXT);
    if (pestro->pgd != NULL)
        ExFreePoolWithTag(pestro->pgd, GDITAG_TEXT);
    if (pestro->pgp != NULL)
        ExFreePoolWithTag(pestro->pgp, GDITAG_TEXT);

    RtlZeroMemory(pestro, sizeof(*pestro));
}

static
PESTROBJ
EngpEstrobjFromFontObj(
    _In_ FONTOBJ *pfo)
{
    PESTROBJ pestro;

    if (pfo == NULL)
        return NULL;

    pestro = CONTAINING_RECORD(pfo, ESTROBJ, FontObj);
    if (pfo->pvProducer != pestro)
        return NULL;

    ASSERT(pestro->bFinalized);
    return pestro;
}

ULONG
APIENTRY
FONTOBJ_cGetGlyphs(
    IN FONTOBJ *FontObj,
    IN ULONG    Mode,
    IN ULONG    NumGlyphs,
    IN HGLYPH  *GlyphHandles,
    IN PVOID   *OutGlyphs)
{
    PESTROBJ pestro;
    HGLYPH hg;

    UNREFERENCED_PARAMETER(NumGlyphs);

    pestro = EngpEstrobjFromFontObj(FontObj);
    if (pestro == NULL || GlyphHandles == NULL || OutGlyphs == NULL)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    if (Mode != FO_GLYPHBITS)
    {
        /* TODO: glyph outlines as PATHOBJs (FO_PATHOBJ) */
        EngSetLastError(ERROR_NOT_SUPPORTED);
        return 0;
    }

    hg = GlyphHandles[0];
    if (hg >= pestro->StrObj.cGlyphs)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    ASSERT(pestro->pgd[hg].hg == hg);
    *OutGlyphs = &pestro->pgd[hg];
    return 1;
}

VOID
APIENTRY
FONTOBJ_vGetInfo(
    IN  FONTOBJ *FontObj,
    IN  ULONG InfoSize,
    OUT PFONTINFO FontInfo)
{
    PESTROBJ pestro;
    FONTINFO fi;

    pestro = EngpEstrobjFromFontObj(FontObj);
    if (pestro == NULL || FontInfo == NULL)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return;
    }

    RtlZeroMemory(&fi, sizeof(fi));
    fi.cjThis = sizeof(fi);
    fi.cGlyphsSupported = pestro->StrObj.cGlyphs;
    if (pestro->FontObj.flFontType & FO_GRAY16)
        fi.cjMaxGlyph4 = pestro->cjMaxGlyph;
    else
        fi.cjMaxGlyph1 = pestro->cjMaxGlyph;

    RtlCopyMemory(FontInfo, &fi, min(InfoSize, (ULONG)sizeof(fi)));
}

BOOL
APIENTRY
IntEngTextOut(
    _Inout_ SURFOBJ *pso,
    _In_ PESTROBJ pestro,
    _In_opt_ CLIPOBJ *pco,
    _In_ BRUSHOBJ *pboFore,
    _In_ BRUSHOBJ *pboOpaque,
    _In_ POINTL *pptlOrg)
{
    SURFACE *psurf;
    PDEVOBJ *ppdev;
    BOOL bResult;

    ASSERT(pso != NULL);
    ASSERT(pestro != NULL);
    ASSERT(pestro->bFinalized);
    ASSERT(pestro->StrObj.cGlyphs != 0);
    ASSERT(pestro->FontObj.pvConsumer == NULL);
    ASSERT(pboFore != NULL);

    psurf = CONTAINING_RECORD(pso, SURFACE, SurfObj);
    ppdev = (PDEVOBJ *)pso->hdev;
    ASSERT(psurf->flags & HOOK_TEXTOUT);
    ASSERT(ppdev != NULL);
    ASSERT(ppdev->DriverFunctions.TextOut != NULL);

    if (psurf->pSolid != NULL)
        SOLID_vForget(psurf, &pestro->StrObj.rclBkGround);

    STROBJ_vEnumStart(&pestro->StrObj);
    bResult = ppdev->DriverFunctions.TextOut(pso,
                                             &pestro->StrObj,
                                             &pestro->FontObj,
                                             pco,
                                             NULL,
                                             NULL,
                                             pboFore,
                                             pboOpaque,
                                             pptlOrg,
                                             ESTROBJ_MIX_COPYPEN);

    if (pestro->FontObj.pvConsumer != NULL)
    {
        if (ppdev->DriverFunctions.DestroyFont != NULL)
            ppdev->DriverFunctions.DestroyFont(&pestro->FontObj);
        pestro->FontObj.pvConsumer = NULL;
    }

    return bResult;
}

static
BOOLEAN
EngpNextGlyph(
    _In_ STROBJ *pstro,
    _Inout_ PGLYPHPOS *ppgp,
    _Inout_ ULONG *pcRemaining,
    _Inout_ BOOL *pbMore)
{
    if (*pcRemaining == 0)
    {
        while (*pbMore)
        {
            ULONG c = 0;
            BOOL bMore = STROBJ_bEnum(pstro, &c, ppgp);

            if (bMore == DDI_ERROR)
                return FALSE;
            *pbMore = bMore;
            if (c != 0)
            {
                *pcRemaining = c;
                break;
            }
        }
        if (*pcRemaining == 0)
            return FALSE;
    }
    else
    {
        (*ppgp)++;
    }

    (*pcRemaining)--;
    return TRUE;
}

BOOL
APIENTRY
EngTextOut(
    SURFOBJ  *pso,
    STROBJ   *pstro,
    FONTOBJ  *pfo,
    CLIPOBJ  *pco,
    RECTL    *prclExtra,
    RECTL    *prclOpaque,
    BRUSHOBJ *pboFore,
    BRUSHOBJ *pboOpaque,
    POINTL   *pptlOrg,
    MIX       mix)
{
    static const POINTL ptlZero = { 0, 0 };
    POINTL ptlOrg, ptlChar, ptlMask;
    SURFACE *psurf;
    EXLATEOBJ exloRGB2Dst, exloDst2RGB;
    HBITMAP hbmMask = NULL;
    SURFOBJ *psoMask = NULL;
    SIZEL sizlMask = { 0, 0 };
    PGLYPHPOS pgp = NULL;
    ULONG cRemaining = 0, x, y;
    BOOL bMore, bResult = TRUE, bFirst = TRUE, bGray16;
    GLYPHBITS *pgb;
    RECTL rclGlyph, rclSurface;

    UNREFERENCED_PARAMETER(prclExtra);

    if (pso == NULL || pstro == NULL || pfo == NULL || pboFore == NULL ||
        (prclOpaque != NULL && pboOpaque == NULL))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (pso->iType != STYPE_BITMAP)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if ((mix & 0xFF) != R2_COPYPEN)
    {
        /* FIXME: only the copy foreground mix that GDI passes to DrvTextOut is rendered */
        EngSetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }

    psurf = CONTAINING_RECORD(pso, SURFACE, SurfObj);
    if (psurf->ppal == NULL)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    ptlOrg = pptlOrg ? *pptlOrg : ptlZero;

    if (prclOpaque != NULL &&
        !EngBitBlt(pso, NULL, NULL, pco, NULL, prclOpaque, NULL, NULL, pboOpaque, &ptlOrg, ROP4_PATCOPY))
    {
        return FALSE;
    }

    bGray16 = (pfo->flFontType & FO_GRAY16) != 0;

    STROBJ_vEnumStart(pstro);
    bMore = TRUE;
    while (EngpNextGlyph(pstro, &pgp, &cRemaining, &bMore))
    {
        if (pgp->pgdf == NULL || pgp->pgdf->pgb == NULL)
        {
            EngSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        sizlMask.cx = max(sizlMask.cx, pgp->pgdf->pgb->sizlBitmap.cx);
        sizlMask.cy = max(sizlMask.cy, pgp->pgdf->pgb->sizlBitmap.cy);
    }

    if (sizlMask.cx <= 0 || sizlMask.cy <= 0)
        return TRUE;

    hbmMask = EngCreateBitmap(sizlMask, WIDTH_BYTES_ALIGN32(sizlMask.cx, 8), BMF_8BPP, BMF_TOPDOWN, NULL);
    if (hbmMask == NULL)
        return FALSE;

    psoMask = EngLockSurface((HSURF)hbmMask);
    if (psoMask == NULL)
    {
        EngDeleteSurface((HSURF)hbmMask);
        return FALSE;
    }

    EXLATEOBJ_vInitialize(&exloRGB2Dst, &gpalRGB, psurf->ppal, 0, 0, 0);
    EXLATEOBJ_vInitialize(&exloDst2RGB, psurf->ppal, &gpalRGB, 0, 0, 0);

    rclSurface.left = 0;
    rclSurface.top = 0;
    rclSurface.right = pso->sizlBitmap.cx;
    rclSurface.bottom = pso->sizlBitmap.cy;

    ptlChar = ptlZero;
    pgp = NULL;
    cRemaining = 0;
    STROBJ_vEnumStart(pstro);
    bMore = TRUE;
    while (EngpNextGlyph(pstro, &pgp, &cRemaining, &bMore))
    {
        if (bFirst || pstro->ulCharInc == 0)
        {
            ptlChar = pgp->ptl;
        }
        else if (pstro->flAccel & SO_VERTICAL)
        {
            ptlChar.y += (pstro->flAccel & SO_REVERSED) ? -(LONG)pstro->ulCharInc : (LONG)pstro->ulCharInc;
        }
        else
        {
            ptlChar.x += (pstro->flAccel & SO_REVERSED) ? -(LONG)pstro->ulCharInc : (LONG)pstro->ulCharInc;
        }
        bFirst = FALSE;

        pgb = pgp->pgdf->pgb;
        if (pgb->sizlBitmap.cx <= 0 || pgb->sizlBitmap.cy <= 0)
            continue;

        ASSERT(pgb->sizlBitmap.cx <= sizlMask.cx);
        ASSERT(pgb->sizlBitmap.cy <= sizlMask.cy);

        rclGlyph.left = ptlChar.x + pgb->ptlOrigin.x;
        rclGlyph.top = ptlChar.y + pgb->ptlOrigin.y;
        rclGlyph.right = rclGlyph.left + pgb->sizlBitmap.cx;
        rclGlyph.bottom = rclGlyph.top + pgb->sizlBitmap.cy;

        ptlMask.x = 0;
        ptlMask.y = 0;
        if (rclGlyph.left < rclSurface.left)
            ptlMask.x = rclSurface.left - rclGlyph.left;
        if (rclGlyph.top < rclSurface.top)
            ptlMask.y = rclSurface.top - rclGlyph.top;
        if (!RECTL_bIntersectRect(&rclGlyph, &rclGlyph, &rclSurface))
            continue;

        for (y = 0; y < (ULONG)pgb->sizlBitmap.cy; y++)
        {
            const BYTE *pjSrc = pgb->aj + (SIZE_T)y * EngpGlyphRowBytes(pgb->sizlBitmap.cx, bGray16);
            PBYTE pjDst = (PBYTE)psoMask->pvScan0 + (LONG_PTR)y * psoMask->lDelta;

            for (x = 0; x < (ULONG)pgb->sizlBitmap.cx; x++)
            {
                if (bGray16)
                    pjDst[x] = (BYTE)(((pjSrc[x / 2] >> ((x & 1) ? 0 : 4)) & 0xF) * 17);
                else
                    pjDst[x] = (pjSrc[x / 8] & (0x80 >> (x % 8))) ? 0xFF : 0;
            }
        }

        if (!IntEngMaskBlt(pso,
                           psoMask,
                           pco,
                           &exloRGB2Dst.xlo,
                           &exloDst2RGB.xlo,
                           &rclGlyph,
                           &ptlMask,
                           pboFore,
                           &ptlOrg,
                           FALSE,
                           bGray16))
        {
            bResult = FALSE;
            break;
        }
    }

    EXLATEOBJ_vCleanup(&exloDst2RGB);
    EXLATEOBJ_vCleanup(&exloRGB2Dst);
    EngUnlockSurface(psoMask);
    EngDeleteSurface((HSURF)hbmMask);
    return bResult;
}
