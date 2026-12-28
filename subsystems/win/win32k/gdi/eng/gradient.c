/*
 * COPYRIGHT:         See COPYING in the top level directory
 * PROJECT:           ReactOS kernel
 * PURPOSE:           GDI Driver Gradient Functions
 * FILE:              win32ss/gdi/eng/gradient.c
 * PROGRAMER:         Thomas Weidenmueller
 */

#include <win32k.h>

#define NDEBUG
#include <debug.h>

#define VERTEX(n) (pVertex + gt->n)
#define COMPAREVERTEX(a, b) ((a)->x == (b)->x && (a)->y == (b)->y)

static const BYTE gajBayer4x4[4][4] =
{
    {  0,  8,  2, 10 },
    { 12,  4, 14,  6 },
    {  3, 11,  1,  9 },
    { 15,  7, 13,  5 }
};

/* GDI's ordered dither for gradients into palette surfaces, indexed [y & 15][x & 15] from the dither origin */
static const BYTE gajGradientDither16x16[16][16] =
{
    {   8,  72,  24,  88,  12,  76,  28,  92,   9,  73,  25,  89,  13,  77,  29,  93 },
    { 104,  40, 120,  56, 108,  44, 124,  60, 105,  41, 121,  57, 109,  45, 125,  61 },
    {  16,  80,   0,  64,  20,  84,   4,  68,  17,  81,   1,  65,  21,  85,   5,  69 },
    { 112,  48,  96,  32, 116,  52, 100,  36, 113,  49,  97,  33, 117,  53, 101,  37 },
    {  14,  78,  30,  94,  10,  74,  26,  90,  15,  79,  31,  95,  11,  75,  27,  91 },
    { 110,  46, 126,  62, 106,  42, 122,  58, 111,  47, 126,  63, 107,  43, 123,  59 },
    {  22,  86,   6,  70,  18,  82,   2,  66,  23,  87,   7,  71,  19,  83,   3,  67 },
    { 118,  54, 102,  38, 114,  50,  98,  34, 119,  55, 103,  39, 115,  51,  99,  35 },
    {   9,  73,  25,  89,  13,  77,  29,  93,   8,  72,  24,  88,  12,  76,  28,  92 },
    { 105,  41, 121,  57, 109,  45, 125,  61, 104,  40, 120,  56, 108,  44, 124,  60 },
    {  17,  81,   1,  65,  21,  85,   5,  69,  16,  80,   0,  64,  20,  84,   4,  68 },
    { 113,  49,  97,  33, 117,  53, 101,  37, 112,  48,  96,  32, 116,  52, 100,  36 },
    {  15,  79,  31,  95,  11,  75,  27,  91,  14,  78,  30,  94,  10,  74,  26,  90 },
    { 111,  47, 126,  63, 107,  43, 123,  59, 110,  46, 126,  62, 106,  42, 122,  58 },
    {  23,  87,   7,  71,  19,  83,   3,  67,  22,  86,   6,  70,  18,  82,   2,  66 },
    { 119,  55, 103,  39, 115,  51,  99,  35, 118,  54, 102,  38, 114,  50,  98,  34 },
};

typedef struct _GRADIENT_OUT
{
    SURFOBJ *psoOutput;
    XLATEOBJ *pxlo;
    POINTL Translate;
    BOOL bAlpha;
    POINTL ptlDitherOrg;
    BOOL bInverse;
    BYTE ajInverse[3 * 3 * 3];
} GRADIENT_OUT, *PGRADIENT_OUT;

/* Palette index of the 5-5-5 colour cells the dither reaches (levels 0, 16 and 31 per channel):
   the entry nearest the cell centre, the first one on a tie */
static VOID
GradientCreateInverseTable(PPALETTE ppal, PBYTE pjTable)
{
    static const ULONG aulLevel[3] = { 0, 16, 31 };
    ULONG r, g, b, i, ulBest, ulDist, ulBestDist;
    LONG dr, dg, db;

    ASSERT(ppal->NumColors > 0 && ppal->NumColors <= 256);

    for (r = 0; r < 3; r++)
    {
        for (g = 0; g < 3; g++)
        {
            for (b = 0; b < 3; b++)
            {
                ulBest = 0;
                ulBestDist = MAXULONG;
                for (i = 0; i < ppal->NumColors; i++)
                {
                    dr = (LONG)ppal->IndexedColors[i].peRed - (LONG)(aulLevel[r] * 8 + 4);
                    dg = (LONG)ppal->IndexedColors[i].peGreen - (LONG)(aulLevel[g] * 8 + 4);
                    db = (LONG)ppal->IndexedColors[i].peBlue - (LONG)(aulLevel[b] * 8 + 4);
                    ulDist = (ULONG)(dr * dr + dg * dg + db * db);
                    if (ulDist < ulBestDist)
                    {
                        ulBestDist = ulDist;
                        ulBest = i;
                    }
                }
                pjTable[(r * 3 + g) * 3 + b] = (BYTE)ulBest;
            }
        }
    }
}

/* Three-level quantisation of a dithered 8-bit channel, as the level of a 5-bit cell coordinate */
static ULONG
GradientQuantize3(ULONG v)
{
    ASSERT(v < 0x180);
    if (v < 128)
        return 0;
    if (v < 255)
        return 1;
    return 2;
}

static ULONG
GradientDither(ULONG c, LONG x, LONG y)
{
    LONG v = (LONG)(c / 128) + gajBayer4x4[y & 3][x & 3];

    v = min(31, max(0, v / 16));
    return (v << 3) | (v >> 2);
}

static VOID
GradientPutPixel(PGRADIENT_OUT pgo, LONG x, LONG y, ULONG r, ULONG g, ULONG b, ULONG a)
{
    ULONG ulColor;

    if (pgo->bInverse)
    {
        ULONG d = gajGradientDither16x16[(y + pgo->ptlDitherOrg.y) & 15][(x + pgo->ptlDitherOrg.x) & 15];

        r >>= 8;
        g >>= 8;
        b >>= 8;
        ASSERT(r <= 0xff && g <= 0xff && b <= 0xff);
        if (pgo->psoOutput->iBitmapFormat == BMF_1BPP)
        {
            /* A 1 bpp channel is either off or full */
            ulColor = pgo->ajInverse[(((r + 2 * d >= 0xff) ? 2 : 0) * 3 +
                                      ((g + 2 * d >= 0xff) ? 2 : 0)) * 3 +
                                     ((b + 2 * d >= 0xff) ? 2 : 0)];
        }
        else
        {
            ulColor = pgo->ajInverse[(GradientQuantize3(r + d) * 3 +
                                      GradientQuantize3(g + d)) * 3 +
                                     GradientQuantize3(b + d)];
        }
        DibFunctionsForBitmapFormat[pgo->psoOutput->iBitmapFormat].DIB_PutPixel(
            pgo->psoOutput, x + pgo->Translate.x, y + pgo->Translate.y, ulColor);
        return;
    }

    if (pgo->psoOutput->iBitmapFormat == BMF_16BPP)
    {
        r = GradientDither(r, x, y);
        g = GradientDither(g, x, y);
        b = GradientDither(b, x, y);
    }
    else
    {
        r >>= 8;
        g >>= 8;
        b >>= 8;
    }

    ulColor = XLATEOBJ_iXlate(pgo->pxlo, RGB(r, g, b));
    if (pgo->bAlpha)
        ulColor |= (a >> 8) << 24;

    DibFunctionsForBitmapFormat[pgo->psoOutput->iBitmapFormat].DIB_PutPixel(
        pgo->psoOutput, x + pgo->Translate.x, y + pgo->Translate.y, ulColor);
}

static VOID
GradientInit(PGRADIENT_OUT pgo, SURFOBJ *psoDest, XLATEOBJ *pxlo, POINTL *pptlDitherOrg)
{
    SURFACE *psurf = CONTAINING_RECORD(psoDest, SURFACE, SurfObj);

    pgo->bInverse = FALSE;
    pgo->ptlDitherOrg.x = pptlDitherOrg ? pptlDitherOrg->x : 0;
    pgo->ptlDitherOrg.y = pptlDitherOrg ? pptlDitherOrg->y : 0;
    /* Palette surfaces take an ordered dither through the inverse colour table */
    /* TODO: halftone palettes use six levels per channel and their own dither matrix */
    if ((psoDest->iBitmapFormat == BMF_1BPP || psoDest->iBitmapFormat == BMF_4BPP ||
         psoDest->iBitmapFormat == BMF_8BPP) &&
        psurf->ppal && (psurf->ppal->flFlags & PAL_INDEXED) &&
        psurf->ppal->NumColors > 0 && psurf->ppal->NumColors <= 256)
    {
        GradientCreateInverseTable(psurf->ppal, pgo->ajInverse);
        pgo->bInverse = TRUE;
    }

    pgo->pxlo = pxlo;
    pgo->bAlpha = (psoDest->iBitmapFormat == BMF_32BPP) && psurf->ppal &&
                  (psurf->ppal->flFlags & PAL_BGR) &&
                  !(psurf->ppal->flFlags & PAL_BITFIELDS);
}

static BOOL
GradientBegin(PGRADIENT_OUT pgo, INTENG_ENTER_LEAVE *pEnterLeave, SURFOBJ *psoDest,
              XLATEOBJ *pxlo, RECTL *prclBounds, POINTL *pptlDitherOrg)
{
    GradientInit(pgo, psoDest, pxlo, pptlDitherOrg);
    return IntEngEnter(pEnterLeave, psoDest, prclBounds, FALSE, &pgo->Translate, &pgo->psoOutput);
}

static VOID
GradientPutRectPixel(PGRADIENT_OUT pgo, const TRIVERTEX *v, BOOL Horizontal, LONG x, LONG y)
{
    ULONGLONG len, pos;

    if (Horizontal)
    {
        len = v[1].x - v[0].x;
        pos = x - v[0].x;
    }
    else
    {
        len = v[1].y - v[0].y;
        pos = y - v[0].y;
    }

    GradientPutPixel(pgo, x, y,
        (ULONG)((v[0].Red   * (len - pos) + v[1].Red   * pos) / len),
        (ULONG)((v[0].Green * (len - pos) + v[1].Green * pos) / len),
        (ULONG)((v[0].Blue  * (len - pos) + v[1].Blue  * pos) / len),
        (ULONG)((v[0].Alpha * (len - pos) + v[1].Alpha * pos) / len));
}

static VOID
GradientFillArea(PGRADIENT_OUT pgo, const TRIVERTEX *v, BOOL Horizontal, const RECTL *prcl)
{
    ULONG cBits = BitsPerFormat(pgo->psoOutput->iBitmapFormat);
    ULONG cPeriod = pgo->bInverse ? 16 : (pgo->psoOutput->iBitmapFormat == BMF_16BPP ? 4 : 1);
    ULONG cx = prcl->right - prcl->left;
    ULONG cy = prcl->bottom - prcl->top;
    ULONG cRows = Horizontal ? min(cPeriod, cy) : 1;
    ULONG cjRow = WIDTH_BYTES_ALIGN32(cx, cBits);
    ULONG cjLine = cx * cBits / 8;
    ULONG cjDone, iRow;
    GRADIENT_OUT goRow;
    SURFOBJ soRow;
    PBYTE pjRows = NULL, pjRow, pjDest;
    LONG x, y;

    if (cBits >= 8 && cx > cPeriod && cy > cRows)
        pjRows = EngAllocMem(0, cjRow * cRows, GDITAG_TEMP);

    if (!pjRows)
    {
        for (y = prcl->top; y < prcl->bottom; y++)
        {
            for (x = prcl->left; x < prcl->right; x++)
                GradientPutRectPixel(pgo, v, Horizontal, x, y);
        }
        return;
    }

    soRow = *pgo->psoOutput;
    soRow.sizlBitmap.cx = cx;
    soRow.sizlBitmap.cy = cRows;
    soRow.pvBits = soRow.pvScan0 = pjRows;
    soRow.lDelta = cjRow;
    goRow = *pgo;
    goRow.psoOutput = &soRow;
    goRow.Translate.x = -prcl->left;

    pjDest = (PBYTE)pgo->psoOutput->pvScan0 +
             (prcl->top + pgo->Translate.y) * pgo->psoOutput->lDelta +
             (LONG)((prcl->left + pgo->Translate.x) * (LONG)cBits / 8);

    for (y = prcl->top; y < prcl->bottom; y++)
    {
        iRow = Horizontal ? (ULONG)(y - prcl->top) % cPeriod : 0;
        pjRow = pjRows + iRow * cjRow;
        goRow.Translate.y = (LONG)iRow - y;

        if (!Horizontal)
        {
            for (x = prcl->left; x < prcl->left + (LONG)cPeriod; x++)
                GradientPutRectPixel(&goRow, v, FALSE, x, y);
            for (cjDone = cPeriod * cBits / 8; cjDone < cjLine; cjDone *= 2)
                RtlCopyMemory(pjRow + cjDone, pjRow, min(cjDone, cjLine - cjDone));
        }
        else if ((ULONG)(y - prcl->top) < cRows)
        {
            for (x = prcl->left; x < prcl->right; x++)
                GradientPutRectPixel(&goRow, v, TRUE, x, y);
        }

        RtlCopyMemory(pjDest, pjRow, cjLine);
        pjDest += pgo->psoOutput->lDelta;
    }

    EngFreeMem(pjRows);
}

static BOOL
GradientFillDeviceRect(PGRADIENT_OUT pgo, SURFOBJ *psoDest, CLIPOBJ *pco, const TRIVERTEX *v,
                       BOOL Horizontal, RECTL *prclBounds)
{
    SURFACE *psurfDest = CONTAINING_RECORD(psoDest, SURFACE, SurfObj);
    SURFACE *psurfTemp;
    POINTL ptlSource = { 0, 0 };
    BOOL Ret;

    if (!(psurfDest->flags & HOOK_COPYBITS))
        return FALSE;

    psurfTemp = SURFACE_AllocSurface(STYPE_BITMAP,
                                     prclBounds->right - prclBounds->left,
                                     prclBounds->bottom - prclBounds->top,
                                     psoDest->iBitmapFormat,
                                     0, 0, 0, NULL);
    if (!psurfTemp)
        return FALSE;

    pgo->psoOutput = &psurfTemp->SurfObj;
    pgo->Translate.x = -prclBounds->left;
    pgo->Translate.y = -prclBounds->top;
    GradientFillArea(pgo, v, Horizontal, prclBounds);
    Ret = EngCopyBits(psoDest, &psurfTemp->SurfObj, pco, NULL, prclBounds, &ptlSource);

    GDIOBJ_vDeleteObject(&psurfTemp->BaseObject);
    return Ret;
}

static LONG
GradientEdgeCoord(LONG y, LONG x1, LONG y1, LONG x2, LONG y2)
{
    if (x2 > x1)
        return x2 + (y - y2) * (x2 - x1) / (y2 - y1);
    return x1 + (y - y1) * (x2 - x1) / (y2 - y1);
}

/* FUNCTIONS ******************************************************************/

BOOL
FASTCALL
IntEngGradientFillRect(
    IN SURFOBJ  *psoDest,
    IN CLIPOBJ  *pco,
    IN XLATEOBJ  *pxlo,
    IN TRIVERTEX  *pVertex,
    IN ULONG  nVertex,
    IN PGRADIENT_RECT gRect,
    IN RECTL  *prclExtents,
    IN POINTL  *pptlDitherOrg,
    IN BOOL Horizontal)
{
    GRADIENT_OUT go;
    INTENG_ENTER_LEAVE EnterLeave;
    RECT_ENUM RectEnum;
    TRIVERTEX v[2];
    RECTL rcBounds, rcFill;
    BOOL EnumMore;
    ULONG i, i0, i1;

    i0 = gRect->UpperLeft;
    i1 = gRect->LowerRight;
    if (i0 >= nVertex || i1 >= nVertex)
        return FALSE;

    if (Horizontal ? (pVertex[i1].x < pVertex[i0].x) : (pVertex[i1].y < pVertex[i0].y))
    {
        ULONG iTmp = i0;
        i0 = i1;
        i1 = iTmp;
    }
    v[0] = pVertex[i0];
    v[1] = pVertex[i1];

    if (Horizontal)
    {
        rcBounds.left = v[0].x;
        rcBounds.right = v[1].x;
        rcBounds.top = min(v[0].y, v[1].y);
        rcBounds.bottom = max(v[0].y, v[1].y);
    }
    else
    {
        rcBounds.left = min(v[0].x, v[1].x);
        rcBounds.right = max(v[0].x, v[1].x);
        rcBounds.top = v[0].y;
        rcBounds.bottom = v[1].y;
    }

    if (!RECTL_bIntersectRect(&rcBounds, &rcBounds, &pco->rclBounds))
        return TRUE;

    rcFill.left = 0;
    rcFill.top = 0;
    rcFill.right = psoDest->sizlBitmap.cx;
    rcFill.bottom = psoDest->sizlBitmap.cy;
    if (!RECTL_bIntersectRect(&rcBounds, &rcBounds, &rcFill))
        return TRUE;

    if (psoDest->iType != STYPE_BITMAP && (!psoDest->pvScan0 || !psoDest->lDelta))
    {
        GradientInit(&go, psoDest, pxlo, pptlDitherOrg);
        return GradientFillDeviceRect(&go, psoDest, pco, v, Horizontal, &rcBounds);
    }

    if (!GradientBegin(&go, &EnterLeave, psoDest, pxlo, &rcBounds, pptlDitherOrg))
        return FALSE;

    CLIPOBJ_cEnumStart(pco, FALSE, CT_RECTANGLES, CD_RIGHTDOWN, 0);
    do
    {
        EnumMore = CLIPOBJ_bEnum(pco, (ULONG)sizeof(RectEnum), (PVOID)&RectEnum);
        for (i = 0; i < RectEnum.c; i++)
        {
            if (!RECTL_bIntersectRect(&rcFill, &RectEnum.arcl[i], &rcBounds))
                continue;

            GradientFillArea(&go, v, Horizontal, &rcFill);
        }
    }
    while (EnumMore);

    return IntEngLeave(&EnterLeave);
}

BOOL
FASTCALL
IntEngGradientFillTriangle(
    IN SURFOBJ  *psoDest,
    IN CLIPOBJ  *pco,
    IN XLATEOBJ  *pxlo,
    IN TRIVERTEX  *pVertex,
    IN ULONG  nVertex,
    IN PGRADIENT_TRIANGLE gTriangle,
    IN RECTL  *prclExtents,
    IN POINTL  *pptlDitherOrg)
{
    GRADIENT_OUT go;
    INTENG_ENTER_LEAVE EnterLeave;
    RECT_ENUM RectEnum;
    TRIVERTEX v[3];
    RECTL rcBounds, rcFill;
    BOOL EnumMore;
    ULONG i, a, b, c;
    LONG x, y, x1, x2, left, right;
    LONGLONG det, l1, l2;

    a = gTriangle->Vertex1;
    b = gTriangle->Vertex2;
    c = gTriangle->Vertex3;
    if (a >= nVertex || b >= nVertex || c >= nVertex)
        return FALSE;

    if (pVertex[a].y > pVertex[b].y)
    {
        if (pVertex[c].y < pVertex[b].y)
            { v[0] = pVertex[c]; v[1] = pVertex[b]; v[2] = pVertex[a]; }
        else if (pVertex[c].y < pVertex[a].y)
            { v[0] = pVertex[b]; v[1] = pVertex[c]; v[2] = pVertex[a]; }
        else
            { v[0] = pVertex[b]; v[1] = pVertex[a]; v[2] = pVertex[c]; }
    }
    else
    {
        if (pVertex[c].y < pVertex[a].y)
            { v[0] = pVertex[c]; v[1] = pVertex[a]; v[2] = pVertex[b]; }
        else if (pVertex[c].y < pVertex[b].y)
            { v[0] = pVertex[a]; v[1] = pVertex[c]; v[2] = pVertex[b]; }
        else
            { v[0] = pVertex[a]; v[1] = pVertex[b]; v[2] = pVertex[c]; }
    }

    det = (LONGLONG)(v[2].y - v[1].y) * (v[2].x - v[0].x) -
          (LONGLONG)(v[2].x - v[1].x) * (v[2].y - v[0].y);
    if (!det)
        return FALSE;

    rcBounds.left = min(v[0].x, min(v[1].x, v[2].x));
    rcBounds.right = max(v[0].x, max(v[1].x, v[2].x));
    rcBounds.top = v[0].y;
    rcBounds.bottom = v[2].y;
    if (rcBounds.left >= rcBounds.right || rcBounds.top >= rcBounds.bottom)
        return TRUE;

    if (!GradientBegin(&go, &EnterLeave, psoDest, pxlo, &rcBounds, pptlDitherOrg))
        return FALSE;

    CLIPOBJ_cEnumStart(pco, FALSE, CT_RECTANGLES, CD_RIGHTDOWN, 0);
    do
    {
        EnumMore = CLIPOBJ_bEnum(pco, (ULONG)sizeof(RectEnum), (PVOID)&RectEnum);
        for (i = 0; i < RectEnum.c; i++)
        {
            if (!RECTL_bIntersectRect(&rcFill, &RectEnum.arcl[i], &rcBounds))
                continue;

            for (y = rcFill.top; y < rcFill.bottom; y++)
            {
                if (y < v[1].y)
                    x1 = GradientEdgeCoord(y, v[0].x, v[0].y, v[1].x, v[1].y);
                else
                    x1 = GradientEdgeCoord(y, v[1].x, v[1].y, v[2].x, v[2].y);
                x2 = GradientEdgeCoord(y, v[0].x, v[0].y, v[2].x, v[2].y);

                left = max(rcFill.left, min(x1, x2));
                right = min(rcFill.right, max(x1, x2));

                for (x = left; x < right; x++)
                {
                    l1 = (LONGLONG)(v[1].y - v[2].y) * (x - v[2].x) - (LONGLONG)(v[1].x - v[2].x) * (y - v[2].y);
                    l2 = (LONGLONG)(v[2].y - v[0].y) * (x - v[2].x) - (LONGLONG)(v[2].x - v[0].x) * (y - v[2].y);
                    GradientPutPixel(&go, x, y,
                        (ULONG)((v[0].Red   * l1 + v[1].Red   * l2 + v[2].Red   * (det - l1 - l2)) / det),
                        (ULONG)((v[0].Green * l1 + v[1].Green * l2 + v[2].Green * (det - l1 - l2)) / det),
                        (ULONG)((v[0].Blue  * l1 + v[1].Blue  * l2 + v[2].Blue  * (det - l1 - l2)) / det),
                        (ULONG)((v[0].Alpha * l1 + v[1].Alpha * l2 + v[2].Alpha * (det - l1 - l2)) / det));
                }
            }
        }
    }
    while (EnumMore);

    return IntEngLeave(&EnterLeave);
}

static
BOOL
IntEngIsNULLTriangle(TRIVERTEX  *pVertex, GRADIENT_TRIANGLE *gt)
{
    if(COMPAREVERTEX(VERTEX(Vertex1), VERTEX(Vertex2)))
        return TRUE;
    if(COMPAREVERTEX(VERTEX(Vertex1), VERTEX(Vertex3)))
        return TRUE;
    if(COMPAREVERTEX(VERTEX(Vertex2), VERTEX(Vertex3)))
        return TRUE;
    return FALSE;
}


BOOL
APIENTRY
EngGradientFill(
    _Inout_ SURFOBJ *psoDest,
    _In_ CLIPOBJ *pco,
    _In_opt_ XLATEOBJ *pxlo,
    _In_ TRIVERTEX *pVertex,
    _In_ ULONG nVertex,
    _In_ PVOID pMesh,
    _In_ ULONG nMesh,
    _In_ RECTL *prclExtents,
    _In_ POINTL *pptlDitherOrg,
    _In_ ULONG ulMode)
{
    ULONG i;
    BOOL ret = FALSE;

    /* Check for NULL clip object */
    if (pco == NULL)
    {
        /* Use the trivial one instead */
        pco = (CLIPOBJ *)&gxcoTrivial;//.coClient;
    }

    switch(ulMode)
    {
        case GRADIENT_FILL_RECT_H:
        case GRADIENT_FILL_RECT_V:
        {
            PGRADIENT_RECT gr = (PGRADIENT_RECT)pMesh;
            for (i = 0; i < nMesh; i++, gr++)
            {
                if (!IntEngGradientFillRect(psoDest,
                                            pco,
                                            pxlo,
                                            pVertex,
                                            nVertex,
                                            gr,
                                            prclExtents,
                                            pptlDitherOrg,
                                            (ulMode == GRADIENT_FILL_RECT_H)))
                {
                    break;
                }
            }
            ret = TRUE;
            break;
        }
        case GRADIENT_FILL_TRIANGLE:
        {
            PGRADIENT_TRIANGLE gt = (PGRADIENT_TRIANGLE)pMesh;
            for (i = 0; i < nMesh; i++, gt++)
            {
                if (IntEngIsNULLTriangle(pVertex, gt))
                {
                    /* skip empty triangles */
                    continue;
                }
                if (!IntEngGradientFillTriangle(psoDest,
                                                pco,
                                                pxlo,
                                                pVertex,
                                                nVertex,
                                                gt,
                                                prclExtents,
                                                pptlDitherOrg))
                {
                    break;
                }
            }
            ret = TRUE;
            break;
        }
    }

    return ret;
}

BOOL
APIENTRY
IntEngGradientFill(
    IN SURFOBJ *psoDest,
    IN CLIPOBJ *pco,
    IN XLATEOBJ *pxlo,
    IN TRIVERTEX *pVertex,
    IN ULONG nVertex,
    IN PVOID pMesh,
    IN ULONG nMesh,
    IN RECTL *prclExtents,
    IN POINTL *pptlDitherOrg,
    IN ULONG ulMode)
{
    BOOL Ret;
    SURFACE *psurf;
    ASSERT(psoDest);

    psurf = CONTAINING_RECORD(psoDest, SURFACE, SurfObj);
    ASSERT(psurf);

    if ((psoDest->iBitmapFormat == BMF_1BPP) && psurf->ppal &&
        !(psurf->ppal->flFlags & PAL_DIBSECTION))
    {
        return TRUE;
    }

    if ((psurf->flags & HOOK_GRADIENTFILL) && psoDest->iBitmapFormat > BMF_8BPP)
    {
        Ret = GDIDEVFUNCS(psoDest).GradientFill(psoDest,
                                                pco,
                                                pxlo,
                                                pVertex,
                                                nVertex,
                                                pMesh,
                                                nMesh,
                                                prclExtents,
                                                pptlDitherOrg,
                                                ulMode);
    }
    else
    {
        Ret = EngGradientFill(psoDest,
                              pco,
                              pxlo,
                              pVertex,
                              nVertex,
                              pMesh,
                              nMesh,
                              prclExtents,
                              pptlDitherOrg,
                              ulMode);
    }

    return Ret;
}
