/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lines and polygons reach DrvStrokePath and DrvFillPath, and EngStrokePath and EngFillPath render them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/ntgdi/bitblt.c"
#include "subsystems/win/win32k/gdi/eng/pathobj.c"
#include "subsystems/win/win32k/gdi/eng/pathdraw.c"
#define EngLineTo EngLineToUnderTest
#include "subsystems/win/win32k/gdi/eng/lineto.c"
#undef EngLineTo
#include "subsystems/win/win32k/gdi/ntgdi/polyfill.c"
#define DbgDefaultChannel DbgDefaultChannelClip
#include "subsystems/win/win32k/gdi/eng/clip.c"
#undef DbgDefaultChannel
#include "subsystems/win/win32k/gdi/eng/mem.c"
#define IntEngPaint IntEngPaintUnderTest
#include "subsystems/win/win32k/gdi/eng/paint.c"
#undef IntEngPaint
#include "subsystems/win/win32k/gdi/eng/sort.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>
#include <stdio.h>

#define W 64
#define H 64

static BYTE Pixels[H][W];
static char Log[8192];
static ULONG LastError;
static int Blts, FailBlt, Prepared, Brushes;
static RECTL Accumulated;
static REGION TheRegion;

static VOID Note(const char *What)
{
    strcat(Log, What);
    strcat(Log, ";");
}

static VOID Check(const char *Name, const char *Want)
{
    HOST_CHECK_MSG(strcmp(Log, Want) == 0, "%s: want [%s] got [%s]", Name, Want, Log);
    Log[0] = 0;
}

static LONG Allocations(VOID)
{
    return (LONG)(HostPoolAllocations - HostPoolFrees);
}

VOID FASTCALL DC_vForgetOutline(PDC pdc, const RECT *prc)
{
}

VOID APIENTRY EngSetLastError(ULONG iError)
{
    LastError = iError;
}

static BOOL InClip(CLIPOBJ *pco, LONG x, LONG y)
{
    XCLIPOBJ *p = (XCLIPOBJ *)pco;
    ULONG i;

    if (x < 0 || y < 0 || x >= W || y >= H)
        return FALSE;
    if (pco == NULL || pco->iDComplexity == DC_TRIVIAL)
        return TRUE;
    if (pco->iDComplexity == DC_RECT)
        return x >= pco->rclBounds.left && x < pco->rclBounds.right && y >= pco->rclBounds.top &&
               y < pco->rclBounds.bottom;
    for (i = 0; i < p->RectCount; i++)
        if (x >= p->Rects[i].left && x < p->Rects[i].right && y >= p->Rects[i].top && y < p->Rects[i].bottom)
            return TRUE;
    return FALSE;
}

BOOL APIENTRY EngBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                        RECTL *prclTrg, POINTL *pptlSrc, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush, ROP4 rop4)
{
    LONG x, y;

    Blts++;
    if (FailBlt)
        return FALSE;
    if (rop4 != 0xF0F0)
        Note("unexpected rop");
    for (y = prclTrg->top; y < prclTrg->bottom; y++)
        for (x = prclTrg->left; x < prclTrg->right; x++)
            if (InClip(pco, x, y))
                Pixels[y][x]++;
    return TRUE;
}

BOOL APIENTRY IntEngBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                           RECTL *prclTrg, POINTL *pptlSrc, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush, ROP4 Rop4)
{
    Note("software span");
    return TRUE;
}

static VOID Plot(CLIPOBJ *pco, LONG x1, LONG y1, LONG x2, LONG y2)
{
    LONG dx = labs(x2 - x1), dy = labs(y2 - y1), n = max(dx, dy), k = min(dx, dy), e = n >> 1, i;

    for (i = 0; i < n; i++)
    {
        if (InClip(pco, x1, y1))
            Pixels[y1][x1]++;
        e += k;
        if (dx >= dy)
            x1 += x2 > x1 ? 1 : x2 < x1 ? -1 : 0;
        else
            y1 += y2 > y1 ? 1 : y2 < y1 ? -1 : 0;
        if (e >= n)
        {
            e -= n;
            if (dx >= dy)
                y1 += y2 > y1 ? 1 : -1;
            else
                x1 += x2 > x1 ? 1 : -1;
        }
    }
}

BOOL APIENTRY EngLineTo(SURFOBJ *pso, CLIPOBJ *pco, BRUSHOBJ *pbo, LONG x1, LONG y1, LONG x2, LONG y2, RECTL *prclBounds,
                        MIX mix)
{
    if (prclBounds->left > min(x1, x2) || prclBounds->right <= max(x1, x2) || prclBounds->top > min(y1, y2) ||
        prclBounds->bottom <= max(y1, y2))
        Note("bad bounds");
    Plot(pco, x1, y1, x2, y2);
    return TRUE;
}

BOOL APIENTRY IntEngEnter(PINTENG_ENTER_LEAVE EnterLeave, SURFOBJ *psoDest, RECTL *DestRect, BOOL ReadOnly,
                          POINTL *Translate, SURFOBJ **ppsoOutput)
{
    Translate->x = Translate->y = 0;
    *ppsoOutput = psoDest;
    return TRUE;
}

BOOL APIENTRY IntEngLeave(PINTENG_ENTER_LEAVE EnterLeave)
{
    return TRUE;
}

static ULONG SoftwarePixels;

static VOID SoftwareHLine(SURFOBJ *pso, LONG x1, LONG x2, LONG y, ULONG c)
{
    char Text[64];

    snprintf(Text, sizeof(Text), "software line %ld,%ld-%ld,%ld", (long)x1, (long)y, (long)x2, (long)y);
    Note(Text);
}

static VOID SoftwareVLine(SURFOBJ *pso, LONG x, LONG y1, LONG y2, ULONG c)
{
    char Text[64];

    snprintf(Text, sizeof(Text), "software line %ld,%ld-%ld,%ld", (long)x, (long)y1, (long)x, (long)y2);
    Note(Text);
}

static VOID SoftwarePutPixel(SURFOBJ *pso, LONG x, LONG y, ULONG c)
{
    SoftwarePixels++;
}

static ULONG SoftwareGetPixel(SURFOBJ *pso, LONG x, LONG y)
{
    return 0;
}

DIB_FUNCTIONS DibFunctionsForBitmapFormat[BMF_8RLE + 1];

PPOINT FASTCALL GDI_Bezier(const POINT *Points, INT count, PINT nPtsOut)
{
    PPOINT Result = ExAllocatePoolWithTag(PagedPool, 17 * sizeof(POINT), TAG_BEZIER);
    int i;

    if (Result == NULL)
        return NULL;
    for (i = 0; i <= 16; i++)
    {
        double t = i / 16.0, u = 1 - t;
        Result[i].x = (LONG)(u * u * u * Points[0].x + 3 * u * u * t * Points[1].x + 3 * u * t * t * Points[2].x +
                             t * t * t * Points[3].x);
        Result[i].y = (LONG)(u * u * u * Points[0].y + 3 * u * u * t * Points[1].y + 3 * u * t * t * Points[2].y +
                             t * t * t * Points[3].y);
    }
    *nPtsOut = 17;
    return Result;
}

VOID FASTCALL DC_vPrepareDCsForBlit(PDC pdcDest, const RECT *rcDest, PDC pdcSrc, const RECT *rcSrc)
{
    Prepared++;
}

VOID FASTCALL DC_vFinishBlit(PDC pdc1, PDC pdc2)
{
    Prepared--;
}

VOID FASTCALL DC_vUpdateFillBrush(PDC pdc)
{
}

VOID FASTCALL IntUpdateBoundsRect(PDC pdc, PRECTL pRect)
{
    Accumulated = *pRect;
}

VOID NTAPI EBRUSHOBJ_vInit(EBRUSHOBJ *pebo, PBRUSH pbrush, PSURFACE psurf, COLORREF crBackgroundClr,
                           COLORREF crForegroundClr, PPALETTE ppalDC)
{
    pebo->pbrush = pbrush;
    pebo->BrushObject.iSolidColor = 7;
    Brushes++;
}

VOID NTAPI EBRUSHOBJ_vCleanup(EBRUSHOBJ *pebo)
{
    Brushes--;
}

PREGION FASTCALL IntSysCreateRectpRgn(INT LeftRect, INT TopRect, INT RightRect, INT BottomRect)
{
    return &TheRegion;
}

VOID FASTCALL REGION_Delete(PREGION pRgn)
{
}

BOOL FASTCALL REGION_bXformRgn(PREGION prgn, PMATRIX pmx)
{
    return TRUE;
}

INT FASTCALL IntGdiCombineRgn(PREGION prgnDest, PREGION prgnSrc1, PREGION prgnSrc2, INT iCombineMode)
{
    return SIMPLEREGION;
}

BOOL FASTCALL REGION_bOffsetRgn(PREGION prgn, INT cx, INT cy)
{
    return TRUE;
}

INT FASTCALL REGION_GetRgnBox(PREGION Rgn, RECTL *pRect)
{
    *pRect = Rgn->rdh.rcBound;
    return SIMPLEREGION;
}

BOOL APIENTRY IntEngPaint(SURFOBJ *pso, CLIPOBJ *ClipRegion, BRUSHOBJ *pbo, POINTL *BrushOrigin, MIX Mix)
{
    Note("region painted");
    return TRUE;
}

POBJ NTAPI GDIOBJ_AllocObjWithHandle(ULONG ObjectType, ULONG cjSize)
{
    POBJ Object = ExAllocatePoolWithTag(PagedPool, cjSize, GDITAG_PATHOBJ);

    if (Object != NULL)
        RtlZeroMemory(Object, cjSize);
    return Object;
}

VOID NTAPI GDIOBJ_vDeleteObject(POBJ pobj)
{
    ExFreePoolWithTag(pobj, GDITAG_PATHOBJ);
}

static BOOL DriverResult;

static BOOL APIENTRY DriverLineTo(SURFOBJ *pso, CLIPOBJ *pco, BRUSHOBJ *pbo, LONG x1, LONG y1, LONG x2, LONG y2,
                                  RECTL *prclBounds, MIX mix)
{
    char Text[64];

    snprintf(Text, sizeof(Text), "DrvLineTo %ld,%ld-%ld,%ld", (long)x1, (long)y1, (long)x2, (long)y2);
    Note(Text);
    return DriverResult;
}

static VOID NotePath(const char *What, PATHOBJ *ppo)
{
    PATHDATA pd;
    BOOL bMore;
    char Text[64];
    ULONG i;

    snprintf(Text, sizeof(Text), "%s fl%lx curves%lu", What, (unsigned long)ppo->fl, (unsigned long)ppo->cCurves);
    strcat(Log, Text);
    do
    {
        bMore = PATHOBJ_bEnum(ppo, &pd);
        snprintf(Text, sizeof(Text), " [%lx", (unsigned long)pd.flags);
        strcat(Log, Text);
        for (i = 0; i < pd.count; i++)
        {
            snprintf(Text, sizeof(Text), " %ld,%ld", (long)pd.pptfx[i].x, (long)pd.pptfx[i].y);
            strcat(Log, Text);
        }
        strcat(Log, "]");
    } while (bMore);
    strcat(Log, ";");
}

static BOOL APIENTRY DriverStrokePath(SURFOBJ *pso, PATHOBJ *ppo, CLIPOBJ *pco, XFORMOBJ *pxo, BRUSHOBJ *pbo,
                                      POINTL *pptlBrushOrg, LINEATTRS *plineattrs, MIX mix)
{
    if (mix != 0x0D0D || plineattrs->elWidth.l != 1 || plineattrs->fl || plineattrs->pstyle || !pptlBrushOrg)
        Note("bad line attributes");
    NotePath("DrvStrokePath", ppo);
    return DriverResult;
}

static BOOL APIENTRY DriverFillPath(SURFOBJ *pso, PATHOBJ *ppo, CLIPOBJ *pco, BRUSHOBJ *pbo, POINTL *pptlBrushOrg,
                                    MIX mix, FLONG flOptions)
{
    if (mix != 0x0D0D)
        Note("bad mix");
    NotePath(flOptions == FP_WINDINGMODE ? "DrvFillPath winding" : "DrvFillPath alternate", ppo);
    return DriverResult;
}

static SURFACE Screen;
static PDEVOBJ Pdev;
static RECTL ClipRects[] = { { 2, 1, 20, 9 }, { 25, 1, 46, 9 }, { 0, 9, 11, 22 }, { 17, 9, 40, 22 }, { 5, 25, 44, 39 } };

static CLIPOBJ *MakeClip(int Kind)
{
    static XCLIPOBJ Clip;
    RECTL Bounds = { 0, 1, 46, 39 }, Single = { 7, 6, 33, 30 };

    if (Kind == 0)
        return NULL;
    RtlZeroMemory(&Clip, sizeof(Clip));
    Clip.iDComplexity = Kind == 1 ? DC_TRIVIAL : Kind == 2 ? DC_RECT : DC_COMPLEX;
    Clip.rclBounds = Kind == 2 ? Single : Bounds;
    if (Kind == 3)
    {
        Clip.Rects = ClipRects;
        Clip.RectCount = 5;
    }
    else
    {
        Clip.Rects = &Clip.rclBounds;
        Clip.RectCount = 1;
    }
    return (CLIPOBJ *)&Clip;
}

static unsigned Seed = 1;

static int Random(int n)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 16) % n;
}

static int InsidePath(const POINTFIX *p, int n, int x, int y, int winding)
{
    int i, w = 0, c = 0;

    for (i = 0; i < n; i++)
    {
        const POINTFIX *a = &p[i], *b = &p[(i + 1) % n];
        int dir = 1;
        long long s;

        if (a->y == b->y)
            continue;
        if (a->y > b->y)
        {
            const POINTFIX *t = a;
            a = b;
            b = t;
            dir = -1;
        }
        if (y * 16 < a->y || y * 16 >= b->y)
            continue;
        s = (long long)(x * 16 - a->x) * (b->y - a->y) - (long long)(y * 16 - a->y) * (b->x - a->x);
        if (s >= 0)
        {
            w += dir;
            c++;
        }
    }
    return winding ? w != 0 : c & 1;
}

static VOID TestFillPixels(VOID)
{
    static BYTE Want[H][W];
    POINT apt[7];
    BRUSHOBJ Brush = { 1 };
    POINTL Org = { 0, 0 };
    int Round, Bad = 0;
    LONG Before = Allocations();

    for (Round = 0; Round < 3000; Round++)
    {
        int n = 3 + Random(5), i, x, y, winding = Round & 1;
        CLIPOBJ *pco = MakeClip(Round % 4);
        ENGPATH Path;

        for (i = 0; i < n; i++)
        {
            apt[i].x = Random(64) - 8;
            apt[i].y = Random(56) - 8;
        }
        if (!ENGPATH_bInit(&Path, apt, NULL, n, NULL, TRUE, FALSE))
        {
            Bad++;
            continue;
        }
        if (Round % 3 == 0)
            for (i = 0; i < n; i++)
            {
                Path.path.ppdFirst->pd.pptfx[i].x += Random(16);
                Path.path.ppdFirst->pd.pptfx[i].y += Random(16);
            }
        for (y = 0; y < H; y++)
            for (x = 0; x < W; x++)
                Want[y][x] = InClip(pco, x, y) && InsidePath(Path.path.ppdFirst->pd.pptfx, n, x, y, winding);
        memset(Pixels, 0, sizeof(Pixels));
        if (!EngFillPath(&Screen.SurfObj, &Path.epo.po, pco, &Brush, &Org, 0x0D0D,
                         winding ? FP_WINDINGMODE : FP_ALTERNATEMODE))
            Bad++;
        if (memcmp(Want, Pixels, sizeof(Want)))
            Bad++;
        ENGPATH_vCleanup(&Path);
    }
    HOST_CHECK_MSG(Bad == 0, "EngFillPath lights each documented pixel once (%d bad rounds)", Bad);
    HOST_CHECK_MSG(Allocations() == Before, "EngFillPath frees its edges");
}

static VOID TestFillFailures(VOID)
{
    POINT apt[] = { { 2, 2 }, { 30, 4 }, { 9, 33 } };
    POINT Box[] = { { 3, 4 }, { 9, 4 }, { 9, 20 }, { 3, 20 } };
    BRUSHOBJ Brush = { 1 };
    POINTL Org = { 0, 0 };
    ENGPATH Path;
    int i;
    LONG Before = Allocations();

    ENGPATH_bInit(&Path, apt, NULL, 3, NULL, TRUE, FALSE);
    for (i = 0; i < 2; i++)
    {
        HostPoolFailAfter = i;
        LastError = 0;
        HOST_CHECK_MSG(!EngFillPath(&Screen.SurfObj, &Path.epo.po, NULL, &Brush, &Org, 0x0D0D, FP_ALTERNATEMODE) &&
                           LastError == ERROR_NOT_ENOUGH_MEMORY,
                       "EngFillPath reports allocation failure %d", i);
        HostPoolFailAfter = -1;
    }
    FailBlt = 1;
    HOST_CHECK_MSG(!EngFillPath(&Screen.SurfObj, &Path.epo.po, NULL, &Brush, &Org, 0x0D0D, FP_ALTERNATEMODE),
                   "EngFillPath reports a failed blit");
    FailBlt = 0;
    ENGPATH_vCleanup(&Path);
    ENGPATH_bInit(&Path, Box, NULL, 4, NULL, TRUE, FALSE);
    Blts = 0;
    EngFillPath(&Screen.SurfObj, &Path.epo.po, NULL, &Brush, &Org, 0x0D0D, FP_ALTERNATEMODE);
    HOST_CHECK_MSG(Blts == 1, "a rectangle is filled with one blit");
    ENGPATH_vCleanup(&Path);
    HOST_CHECK_MSG(Allocations() == Before, "no leak after failures");
}

static VOID TestClipLines(VOID)
{
    static BYTE Want[H][W];
    LINEATTRS la = { 0 };
    int Round, Bad = 0;
    LONG Before = Allocations();

    la.elWidth.l = 1;
    for (Round = 0; Round < 4000; Round++)
    {
        BYTE ajBuf[FIELD_OFFSET(CLIPLINE, arun) + 3 * sizeof(RUN)];
        CLIPLINE *pcl = (CLIPLINE *)ajBuf;
        POINT apt[5];
        int n = 2 + Random(4), i, close = Random(2) && n > 2;
        CLIPOBJ *pco = MakeClip(Round % 4);
        ENGPATH Path;
        BRUSHOBJ Brush = { 1 };
        BOOL bMore;
        ULONG r;

        for (i = 0; i < n; i++)
        {
            apt[i].x = Random(80) - 16;
            apt[i].y = Random(72) - 16;
        }
        if (!ENGPATH_bInit(&Path, apt, NULL, n, NULL, close, TRUE))
        {
            Bad++;
            continue;
        }
        memset(Pixels, 0, sizeof(Pixels));
        if (EngStrokePath(&Screen.SurfObj, &Path.epo.po, pco, NULL, &Brush, NULL, &la, 0x0D0D) != TRUE)
            Bad++;
        memcpy(Want, Pixels, sizeof(Want));
        memset(Pixels, 0, sizeof(Pixels));
        for (i = 0; i + 1 < n + close; i++)
            Plot(pco, apt[i].x, apt[i].y, apt[(i + 1) % n].x, apt[(i + 1) % n].y);
        if (memcmp(Want, Pixels, sizeof(Want)))
            Bad++;
        memset(Pixels, 0, sizeof(Pixels));
        PATHOBJ_vEnumStartClipLines(&Path.epo.po, pco, &Screen.SurfObj, &la);
        do
        {
            LONG x1, y1, dx, dy, m, k, j;

            bMore = PATHOBJ_bEnumClipLines(&Path.epo.po, sizeof(ajBuf), pcl);
            if (pcl->c > 3)
            {
                Bad++;
                break;
            }
            x1 = pcl->ptfxA.x / 16;
            y1 = pcl->ptfxA.y / 16;
            dx = pcl->ptfxB.x / 16 - x1;
            dy = pcl->ptfxB.y / 16 - y1;
            m = max(labs(dx), labs(dy));
            k = min(labs(dx), labs(dy));
            for (r = 0; r < pcl->c; r++)
                for (j = pcl->arun[r].iStart; j <= pcl->arun[r].iStop; j++)
                {
                    LONG s = (LONG)(((long long)(m >> 1) + (long long)j * k) / m);
                    LONG a = labs(dx) >= labs(dy) ? j : s, b = labs(dx) >= labs(dy) ? s : j;
                    LONG px = x1 + (dx < 0 ? -a : a), py = y1 + (dy < 0 ? -b : b);

                    if (!InClip(pco, px, py))
                    {
                        Bad++;
                        continue;
                    }
                    Pixels[py][px]++;
                }
        } while (bMore);
        if (memcmp(Want, Pixels, sizeof(Want)))
            Bad++;
        ENGPATH_vCleanup(&Path);
    }
    HOST_CHECK_MSG(Bad == 0, "clip line runs cover exactly the pixels GDI lights (%d bad rounds)", Bad);
    Check("stroke bounds hold every line", "");
    HOST_CHECK_MSG(Allocations() == Before, "no leak after strokes");
}

static VOID TestBuilder(VOID)
{
    POINT apt[] = { { 1, 1 }, { 5, 1 }, { 5, 5 }, { 9, 9 }, { 12, 8 }, { 10, 1 }, { 4, 4 }, { 6, 6 }, { 7, 7 } };
    BYTE ajTypes[] = { PT_MOVETO, PT_LINETO, PT_LINETO | PT_CLOSEFIGURE, PT_MOVETO, PT_MOVETO,
                       PT_LINETO, PT_BEZIERTO, PT_BEZIERTO, PT_BEZIERTO };
    BYTE ajBad[] = { PT_LINETO, PT_LINETO }, ajShort[] = { PT_MOVETO, PT_BEZIERTO, PT_BEZIERTO };
    POINT Huge[] = { { 0, 0 }, { 1 << 26, 0 } };
    POINTL Offset = { 1, 0 };
    ENGPATH Path;
    PATHDATA pd;
    LONG Before = Allocations();

    HOST_CHECK_MSG(ENGPATH_bInit(&Path, apt, ajTypes, 9, &Offset, FALSE, FALSE), "ENGPATH_bInit with types");
    PATHOBJ_vEnumStart(&Path.epo.po);
    NotePath("path", &Path.epo.po);
    Check("subpaths, curves and the DC origin are kept",
          "path fl1 curves4 [b 32,16 96,16 96,80] [1 208,128 176,16] [12 80,64 112,96 128,112];");
    ENGPATH_vCleanup(&Path);
    HOST_CHECK_MSG(!ENGPATH_bInit(&Path, apt, ajBad, 2, NULL, FALSE, FALSE), "a path must start with a move");
    HOST_CHECK_MSG(!ENGPATH_bInit(&Path, apt, ajShort, 3, NULL, FALSE, FALSE), "curves need three points");
    HOST_CHECK_MSG(!ENGPATH_bInit(&Path, Huge, NULL, 2, NULL, FALSE, FALSE), "coordinates beyond 28.4 are refused");
    HostPoolFailAfter = 0;
    HOST_CHECK_MSG(!ENGPATH_bInit(&Path, apt, NULL, 2, NULL, FALSE, FALSE), "ENGPATH_bInit reports an allocation failure");
    HostPoolFailAfter = -1;
    ENGPATH_bInit(&Path, apt, NULL, 2, NULL, FALSE, TRUE);
    Path.epo.po.fl |= PO_ENUM_AS_INTEGERS;
    PATHOBJ_vEnumStart(&Path.epo.po);
    PATHOBJ_bEnum(&Path.epo.po, &pd);
    HOST_CHECK_MSG(pd.count == 2 && pd.pptfx[1].x == 5 && pd.pptfx[1].y == 1, "PO_ENUM_AS_INTEGERS returns integers");
    ENGPATH_vCleanup(&Path);
    HOST_CHECK_MSG(Allocations() == Before, "no leak after builds");
}

static VOID TestStyledStroke(VOID)
{
    POINT apt[] = { { 1, 1 }, { 5, 1 } };
    LINEATTRS la = { LA_STYLED };
    BRUSHOBJ Brush = { 1 };
    ENGPATH Path;
    BYTE ajBuf[sizeof(CLIPLINE)];

    ENGPATH_bInit(&Path, apt, NULL, 2, NULL, FALSE, TRUE);
    LastError = 0;
    HOST_CHECK_MSG((ULONG)EngStrokePath(&Screen.SurfObj, &Path.epo.po, NULL, NULL, &Brush, NULL, &la, 0x0D0D) == DDI_ERROR &&
                       LastError == ERROR_NOT_SUPPORTED,
                   "an unsupported line style is an error");
    memset(ajBuf, 0xCC, sizeof(ajBuf));
    PATHOBJ_vEnumStartClipLines(&Path.epo.po, NULL, &Screen.SurfObj, &la);
    HOST_CHECK_MSG(!PATHOBJ_bEnumClipLines(&Path.epo.po, sizeof(ajBuf), (CLIPLINE *)ajBuf) && ((CLIPLINE *)ajBuf)->c == 0,
                   "an unsupported style enumerates no runs");
    ENGPATH_vCleanup(&Path);
}

static VOID TestPolyline(VOID)
{
    static ULONG Dashes[4] = { 2, 2, 2, 2 };
    POINT apt[] = { { 1, 2 }, { 5, 2 }, { 5, 7 } };
    BRUSH Solid = { 0 }, Dashed = { 0 };
    EBRUSHOBJ ebo = { 0 };
    LONG Before = Allocations();

    Solid.flAttrs = BR_IS_SOLID;
    Dashed.flAttrs = BR_IS_SOLID;
    Dashed.ulPenStyle = PS_USERSTYLE;
    Dashed.dwStyleCount = 4;
    Dashed.pStyle = Dashes;
    ebo.BrushObject.iSolidColor = 1;
    ebo.pbrush = &Solid;
    Screen.flags = HOOK_STROKEPATH | HOOK_LINETO;
    DriverResult = TRUE;
    HOST_CHECK_MSG(IntEngPolyline(&Screen.SurfObj, MakeClip(2), &ebo.BrushObject, apt, 3, 0x0B0D, 0, TRUE),
                   "IntEngPolyline");
    Check("a polyline is one DrvStrokePath call", "DrvStrokePath fl4 curves2 [3 16,32 80,32 80,112];");
    IntEngPolyline(&Screen.SurfObj, MakeClip(2), &ebo.BrushObject, apt, 3, 0x0B0D, 0, FALSE);
    Check("an advanced mode DC does not relax the line rules", "DrvStrokePath fl0 curves2 [3 16,32 80,32 80,112];");
    DriverResult = DDI_ERROR;
    HOST_CHECK_MSG(!IntEngPolyline(&Screen.SurfObj, MakeClip(1), &ebo.BrushObject, apt, 3, 0x0B0D, 0, TRUE),
                   "a driver error fails the polyline");
    Check("a driver error is not retried", "DrvStrokePath fl4 curves2 [3 16,32 80,32 80,112];");
    DriverResult = FALSE;
    HOST_CHECK_MSG(IntEngPolyline(&Screen.SurfObj, MakeClip(1), &ebo.BrushObject, apt, 3, 0x0B0D, 0, TRUE),
                   "a refused polyline is drawn by GDI");
    Check("a refused polyline falls back line by line",
          "DrvStrokePath fl4 curves2 [3 16,32 80,32 80,112];"
          "DrvLineTo 1,2-5,2;DrvStrokePath fl0 curves1 [3 16,32 80,32];software line 1,2-5,2;"
          "DrvLineTo 5,2-5,7;DrvStrokePath fl0 curves1 [3 80,32 80,112];software line 5,2-5,7;");
    DriverResult = TRUE;
    ebo.pbrush = &Dashed;
    SoftwarePixels = 0;
    IntEngPolyline(&Screen.SurfObj, MakeClip(1), &ebo.BrushObject, apt, 3, 0x0B0D, 0, TRUE);
    HOST_CHECK_MSG(SoftwarePixels != 0 && strstr(Log, "Drv") == NULL, "a dashed polyline is drawn by GDI: [%s]", Log);
    Log[0] = 0;
    ebo.pbrush = &Solid;
    Screen.flags = HOOK_STROKEPATH;
    IntEngLineToEx(&Screen.SurfObj, MakeClip(1), &ebo.BrushObject, 1, 2, 5, 2, NULL, 0x0B0D, 0, NULL);
    Check("a line uses DrvStrokePath without DrvLineTo", "DrvStrokePath fl0 curves1 [3 16,32 80,32];");
    ebo.BrushObject.iSolidColor = 0xFFFFFFFF;
    IntEngLineToEx(&Screen.SurfObj, MakeClip(1), &ebo.BrushObject, 1, 2, 5, 2, NULL, 0x0B0D, 0, NULL);
    Check("a pattern brush is not stroked by the driver", "software line 1,2-5,2;");
    HOST_CHECK_MSG(Allocations() == Before, "no leak after polylines");
}

static VOID TestFillRgn(VOID)
{
    DC_ATTR Attr = { 0 };
    BRUSH Pen = { 0 }, Null = { 0 };
    DC Dc = { 0 };

    Attr.jFillMode = WINDING;
    Attr.jROP2 = R2_COPYPEN;
    Attr.jBkMode = OPAQUE;
    Pen.flAttrs = BR_IS_SOLID;
    Null.flAttrs = BR_IS_NULL;
    Dc.pdcattr = &Attr;
    Dc.dclevel.pSurface = &Screen;
    Dc.eboFill.pbrush = &Pen;
    HOST_CHECK_MSG(IntGdiFillRgn(&Dc, &TheRegion, &Pen), "IntGdiFillRgn");
    HOST_CHECK_MSG(Brushes == 0, "IntGdiFillRgn releases the brush it initializes");
    HOST_CHECK_MSG(IntGdiFillRgn(&Dc, &TheRegion, NULL) && Brushes == 0, "IntGdiFillRgn with the DC brush");
    Check("both brushes paint", "region painted;region painted;");
    HOST_CHECK_MSG(IntGdiFillRgn(&Dc, &TheRegion, &Null) && Brushes == 0, "IntGdiFillRgn with a NULL brush succeeds");
    Dc.eboFill.pbrush = &Null;
    HOST_CHECK_MSG(IntGdiFillRgn(&Dc, &TheRegion, NULL) && Prepared == 0, "IntGdiFillRgn with a NULL DC brush succeeds");
    Check("a NULL brush paints nothing", "");
    Brushes = 0;
}

static VOID TestEngPath(VOID)
{
    PATHOBJ *ppo;
    POINTFIX apt[] = { { 16, 16 }, { 32, 16 }, { 32, 64 } };
    LONG Before = Allocations();

    ppo = EngCreatePath();
    HOST_CHECK_MSG(ppo != NULL, "EngCreatePath");
    if (ppo == NULL)
        return;
    PATHOBJ_bMoveTo(ppo, apt[0]);
    PATHOBJ_bPolyLineTo(ppo, apt, 3);
    EngDeletePath(ppo);
    HOST_CHECK_MSG(Allocations() == Before, "EngDeletePath frees the points of a driver path");
    HostPoolFailAfter = 1;
    HOST_CHECK_MSG(EngCreatePath() == NULL, "EngCreatePath reports an allocation failure");
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Allocations() == Before, "a failed EngCreatePath leaves nothing behind");
}

static VOID TestPolygon(VOID)
{
    POINT apt[] = { { 1, 2 }, { 5, 2 }, { 5, 4 } };
    RECTL Bounds = { 1, 2, 5, 4 };
    BRUSHOBJ Brush = { 1 };
    POINTL Org = { 0, 0 };
    DC_ATTR Attr = { 0 };
    DC Dc = { 0 };
    LONG Before = Allocations();

    Attr.jFillMode = ALTERNATE;
    Dc.pdcattr = &Attr;
    Screen.flags = HOOK_FILLPATH;
    Pdev.devinfo.flGraphicsCaps = GCAPS_ALTERNATEFILL;
    DriverResult = TRUE;
    HOST_CHECK_MSG(IntFillPolygon(&Dc, &Screen, &Brush, apt, 3, Bounds, &Org, ALTERNATE, R2_COPYPEN), "IntFillPolygon");
    Check("a polygon is one DrvFillPath call", "DrvFillPath alternate fl0 curves2 [b 16,32 80,32 80,64];");
    DriverResult = DDI_ERROR;
    HOST_CHECK_MSG(!IntFillPolygon(&Dc, &Screen, &Brush, apt, 3, Bounds, &Org, ALTERNATE, R2_COPYPEN),
                   "a driver error fails the polygon");
    Check("a driver fill error is not retried", "DrvFillPath alternate fl0 curves2 [b 16,32 80,32 80,64];");
    DriverResult = FALSE;
    HOST_CHECK_MSG(IntFillPolygon(&Dc, &Screen, &Brush, apt, 3, Bounds, &Org, ALTERNATE, R2_COPYPEN),
                   "a refused polygon is filled by GDI");
    HOST_CHECK_MSG(strstr(Log, "];software span;") != NULL, "a refused polygon falls back to spans");
    Log[0] = 0;
    Pdev.devinfo.flGraphicsCaps = GCAPS_WINDINGFILL;
    IntFillPolygon(&Dc, &Screen, &Brush, apt, 3, Bounds, &Org, ALTERNATE, R2_COPYPEN);
    HOST_CHECK_MSG(strstr(Log, "Drv") == NULL && Log[0], "a driver without GCAPS_ALTERNATEFILL is not asked");
    Log[0] = 0;
    Screen.flags = 0;
    Pdev.devinfo.flGraphicsCaps = GCAPS_ALTERNATEFILL;
    IntFillPolygon(&Dc, &Screen, &Brush, apt, 3, Bounds, &Org, ALTERNATE, R2_COPYPEN);
    HOST_CHECK_MSG(strstr(Log, "Drv") == NULL && Log[0], "a driver without HOOK_FILLPATH is not asked");
    Log[0] = 0;
    Screen.flags = HOOK_FILLPATH;
    HOST_CHECK_MSG(!EngpDriverFillsPaths(&Screen.SurfObj, FP_ALTERNATEMODE, TRUE), "curves need GCAPS_BEZIERS");
    HOST_CHECK_MSG(Allocations() == Before, "no leak after polygons");
}

static ENGP_DRIVER_DRAW DriverFill(PDC pdc, PPATH pPath, PBRUSH pbrFill)
{
    BOOL Result;

    if (!PATH_DriverFill(pdc, pPath, pbrFill, &Result))
        return EngpDriverDrawNotHandled;
    return Result ? EngpDriverDrawDone : EngpDriverDrawFailed;
}

static VOID TestPathFill(VOID)
{
    POINT apt[] = { { 1, 2 }, { 9, 2 }, { 9, 6 }, { 3, 3 }, { 5, 3 }, { 5, 5 } };
    BYTE ajTypes[] = { PT_MOVETO, PT_LINETO, PT_LINETO | PT_CLOSEFIGURE, PT_MOVETO, PT_LINETO, PT_LINETO };
    DC_ATTR Attr = { 0 };
    BRUSH Pen = { 0 }, Null = { 0 };
    DC Dc = { 0 };
    PATH Path = { 0 };
    const char *Want = "DrvFillPath winding fl0 curves4 [b 176,352 304,352 304,416] [3 208,368 240,368 240,400];";
    LONG Before = Allocations();

    Attr.jFillMode = WINDING;
    Attr.jROP2 = R2_COPYPEN;
    Attr.jBkMode = OPAQUE;
    Pen.flAttrs = BR_IS_SOLID;
    Null.flAttrs = BR_IS_NULL;
    Dc.pdcattr = &Attr;
    Dc.dclevel.pSurface = &Screen;
    Dc.ptlDCOrig.x = 10;
    Dc.ptlDCOrig.y = 20;
    Dc.erclClip.right = 100;
    Dc.erclClip.bottom = 24;
    Dc.fs = DC_ACCUM_APP;
    Dc.eboFill.pbrush = &Pen;
    Path.pPoints = apt;
    Path.pFlags = ajTypes;
    Path.numEntriesUsed = 6;
    Screen.flags = HOOK_FILLPATH;
    Pdev.devinfo.flGraphicsCaps = GCAPS_WINDINGFILL;
    DriverResult = TRUE;
    HOST_CHECK_MSG(DriverFill(&Dc, &Path, NULL) == EngpDriverDrawDone, "a path fill the driver accepts is done");
    Check("the whole path is one DrvFillPath call", Want);
    HOST_CHECK_MSG(Accumulated.left == 11 && Accumulated.top == 22 && Accumulated.right == 19 && Accumulated.bottom == 24,
                   "drawing bounds are accumulated inside the clip");
    DriverResult = FALSE;
    HOST_CHECK_MSG(DriverFill(&Dc, &Path, &Pen) == EngpDriverDrawNotHandled, "a refused path goes back to GDI");
    Check("a refused path was offered once", Want);
    DriverResult = DDI_ERROR;
    HOST_CHECK_MSG(DriverFill(&Dc, &Path, &Pen) == EngpDriverDrawFailed, "a driver error fails the path");
    Log[0] = 0;
    Attr.jFillMode = ALTERNATE;
    HOST_CHECK_MSG(DriverFill(&Dc, &Path, &Pen) == EngpDriverDrawNotHandled, "the fill mode must be in the driver caps");
    Check("a driver without the fill mode is not asked", "");
    Attr.jFillMode = WINDING;
    DriverResult = TRUE;
    Dc.eboFill.pbrush = &Null;
    HOST_CHECK_MSG(DriverFill(&Dc, &Path, NULL) == EngpDriverDrawNotHandled, "a NULL brush fill is left to GDI");
    Check("a NULL brush never reaches the driver", "");
    HOST_CHECK_MSG(Prepared == 0, "path fills balance the DC lock");
    HOST_CHECK_MSG(Brushes == 0, "path fills release the temporary brush");
    HOST_CHECK_MSG(Allocations() == Before, "no leak after path fills");
}

int main(void)
{
    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_HLine = SoftwareHLine;
    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_VLine = SoftwareVLine;
    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_PutPixel = SoftwarePutPixel;
    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_GetPixel = SoftwareGetPixel;
    Pdev.DriverFunctions.LineTo = DriverLineTo;
    Pdev.DriverFunctions.StrokePath = DriverStrokePath;
    Pdev.DriverFunctions.FillPath = DriverFillPath;
    Screen.SurfObj.hdev = (HDEV)&Pdev;
    Screen.SurfObj.iType = STYPE_BITMAP;
    Screen.SurfObj.iBitmapFormat = BMF_8BPP;
    Screen.SurfObj.sizlBitmap.cx = W;
    Screen.SurfObj.sizlBitmap.cy = H;
    TestBuilder();
    TestFillPixels();
    TestFillFailures();
    TestClipLines();
    TestStyledStroke();
    TestPolyline();
    TestPolygon();
    TestPathFill();
    TestFillRgn();
    TestEngPath();
    return HOST_CHECK_DONE();
}
