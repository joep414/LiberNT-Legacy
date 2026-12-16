/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Polygons honor the fill mode and the raster operation, and a wide pen outlines them in place
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/ntgdi/polyfill.c"
#include "subsystems/win/win32k/gdi/ntgdi/fillshap.c"
#include "subsystems/win/win32k/gdi/eng/paint.c"
#include "subsystems/win/win32k/gdi/eng/mem.c"
#include <hostrt.h>
#include <stdio.h>

#define W 64
#define H 64

static int Pixels[H][W], BadRop, Spans, Scale = 1, FailPath;
static ROP4 WantRop;
static char Log[4096];
static FLONG DriverModes;

static VOID Check(const char *Name, const char *Want)
{
    HOST_CHECK_MSG(strcmp(Log, Want) == 0, "%s: want [%s] got [%s]", Name, Want, Log);
    Log[0] = 0;
}

static LONG Allocations(VOID)
{
    return (LONG)(HostPoolAllocations - HostPoolFrees);
}

VOID APIENTRY EngSetLastError(ULONG iError)
{
}

BOOL APIENTRY IntEngBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                           RECTL *prclTrg, POINTL *pptlSrc, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush, ROP4 Rop4)
{
    LONG x, y;

    Spans++;
    if (Rop4 != WantRop)
        BadRop++;
    for (y = max(prclTrg->top, 0); y < min(prclTrg->bottom, H); y++)
        for (x = max(prclTrg->left, 0); x < min(prclTrg->right, W); x++)
            Pixels[y][x]++;
    return TRUE;
}

BOOL APIENTRY IntEngLineToEx(SURFOBJ *psoDest, CLIPOBJ *ClipObj, BRUSHOBJ *pbo, LONG x1, LONG y1, LONG x2, LONG y2,
                             RECTL *RectBounds, MIX Mix, ULONG iBackColor, PLONG plStyle)
{
    snprintf(Log + strlen(Log), sizeof(Log) - strlen(Log), "line %ld,%ld-%ld,%ld;", (long)x1, (long)y1, (long)x2,
             (long)y2);
    return TRUE;
}

BOOLEAN NTAPI EngpDriverFillsPaths(SURFOBJ *pso, FLONG flOptions, BOOLEAN bBeziers)
{
    return (DriverModes & flOptions) != 0;
}

BOOL NTAPI ENGPATH_bInit(PENGPATH pPath, const POINT *ppt, const BYTE *pjTypes, ULONG cpt, const POINTL *pptlOffset,
                         BOOLEAN bClose, BOOLEAN bIntegers)
{
    return TRUE;
}

VOID NTAPI ENGPATH_vCleanup(PENGPATH pPath)
{
}

ENGP_DRIVER_DRAW NTAPI EngpDriverFillPath(SURFOBJ *pso, PENGPATH pPath, CLIPOBJ *pco, BRUSHOBJ *pbo,
                                          POINTL *pptlBrushOrg, MIX mix, FLONG flOptions)
{
    snprintf(Log + strlen(Log), sizeof(Log) - strlen(Log), "driver fill mode %lu mix %lx;", (unsigned long)flOptions,
             (unsigned long)mix);
    return EngpDriverDrawDone;
}

VOID FASTCALL DC_vUpdateWorldToDevice(PDC pdc)
{
}

VOID FASTCALL DC_vUpdateFillBrush(PDC pdc)
{
}

VOID FASTCALL DC_vUpdateLineBrush(PDC pdc)
{
}

MIX FASTCALL IntGdiLineMix(PDC pdc)
{
    return 0x0D0D;
}

ULONG FASTCALL TranslateCOLORREF(PDC pdc, COLORREF crColor)
{
    return crColor;
}

static PATH ThePath;
static POINT PathPoints[64];
static BYTE PathFlags[64];
static int PathsAlive;

PPATH FASTCALL PATH_CreatePath(int count)
{
    if (FailPath)
        return NULL;
    RtlZeroMemory(&ThePath, sizeof(ThePath));
    ThePath.BaseObject.hHmgr = (HGDIOBJ)&ThePath;
    ThePath.newStroke = TRUE;
    ThePath.pPoints = PathPoints;
    ThePath.pFlags = PathFlags;
    PathsAlive++;
    return &ThePath;
}

BOOL FASTCALL PATH_Delete(HPATH hPath)
{
    HOST_CHECK_MSG(hPath == (HPATH)&ThePath, "only the polygon's own path is deleted");
    if (hPath == (HPATH)&ThePath)
        PathsAlive--;
    return TRUE;
}

VOID NTAPI GDIOBJ_vDereferenceObject(POBJ pobj)
{
}

BOOL FASTCALL PATH_AddEntry(PPATH pPath, const POINT *pPoint, BYTE flags)
{
    pPath->pPoints[pPath->numEntriesUsed] = *pPoint;
    pPath->pFlags[pPath->numEntriesUsed++] = flags;
    return TRUE;
}

BOOL FASTCALL PATH_StrokePath(DC *dc, PPATH pPath)
{
    int i;

    strcat(Log, "stroke");
    for (i = 0; i < pPath->numEntriesUsed; i++)
        snprintf(Log + strlen(Log), sizeof(Log) - strlen(Log), " %d:%ld,%ld", pPath->pFlags[i],
                 (long)pPath->pPoints[i].x, (long)pPath->pPoints[i].y);
    strcat(Log, ";");
    return TRUE;
}

static SURFACE Screen;
static DC_ATTR Attr;
static unsigned Seed = 1;

static int Random(int n)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 16) % n;
}

static VOID SetScale(DC_ATTR *pdcattr, int s)
{
    RtlZeroMemory(&pdcattr->mxWorldToDevice, sizeof(pdcattr->mxWorldToDevice));
    FLOATOBJ_SetLong(&pdcattr->mxWorldToDevice.efM11, s);
    FLOATOBJ_SetLong(&pdcattr->mxWorldToDevice.efM22, s);
    FLOATOBJ_SetLong(&pdcattr->mxWorldToDevice.efM12, 0);
    FLOATOBJ_SetLong(&pdcattr->mxWorldToDevice.efM21, 0);
    FLOATOBJ_SetLong(&pdcattr->mxWorldToDevice.efDx, 0);
    FLOATOBJ_SetLong(&pdcattr->mxWorldToDevice.efDy, 0);
}

static VOID Fill(POINT *apt, int n, BYTE Mode, BYTE Rop)
{
    DC Dc = { 0 };
    BRUSH Solid = { 0 }, Null = { 0 };
    POINT aptCopy[16];

    memcpy(aptCopy, apt, n * sizeof(*apt));
    RtlZeroMemory(&Attr, sizeof(Attr));
    Attr.jFillMode = Mode;
    Attr.jROP2 = Rop;
    SetScale(&Attr, 1);
    Null.flAttrs = BR_IS_NULL;
    Dc.pdcattr = &Attr;
    Dc.dclevel.pSurface = &Screen;
    Dc.dclevel.pbrFill = &Solid;
    Dc.dclevel.pbrLine = &Null;
    memset(Pixels, 0, sizeof(Pixels));
    BadRop = Spans = 0;
    WantRop = Rop == R2_XORPEN ? 0x5A5A : 0xF0F0;
    HOST_CHECK_MSG(IntGdiPolygon(&Dc, aptCopy, n), "the polygon is filled");
}

static int Covers(int x1, int y1, int x2, int y2, int Want)
{
    int x, y;

    for (y = y1; y < y2; y++)
        for (x = x1; x < x2; x++)
            if (Pixels[y][x] != Want)
                return 0;
    return 1;
}

static VOID TestNested(VOID)
{
    /* An outer and an inner square joined by a bridge, wound alike and then in opposite directions */
    POINT Same[] = { { 10, 10 }, { 50, 10 }, { 50, 50 }, { 10, 50 }, { 10, 10 },
                     { 20, 20 }, { 40, 20 }, { 40, 40 }, { 20, 40 }, { 20, 20 } };
    POINT Opposite[] = { { 10, 10 }, { 50, 10 }, { 50, 50 }, { 10, 50 }, { 10, 10 },
                         { 20, 20 }, { 20, 40 }, { 40, 40 }, { 40, 20 }, { 20, 20 } };
    LONG Before = Allocations();

    Fill(Same, 10, WINDING, R2_COPYPEN);
    HOST_CHECK_MSG(Covers(21, 21, 39, 39, 1) && Covers(11, 22, 19, 38, 1) && Covers(42, 11, 49, 49, 1),
                   "winding fills a figure wound twice");
    HOST_CHECK_MSG(Covers(0, 0, W, 10, 0) && Covers(52, 0, W, H, 0), "winding leaves the outside alone");
    Fill(Same, 10, ALTERNATE, R2_COPYPEN);
    HOST_CHECK_MSG(Covers(22, 21, 39, 39, 0) && Covers(11, 22, 19, 38, 1), "alternate leaves a figure wound twice empty");
    Fill(Opposite, 10, WINDING, R2_COPYPEN);
    HOST_CHECK_MSG(Covers(22, 21, 39, 39, 0) && Covers(11, 22, 19, 38, 1), "winding leaves a hole wound the other way");
    HOST_CHECK_MSG(BadRop == 0, "fills use the copy raster operation");
    HOST_CHECK_MSG(Allocations() == Before, "no edges are left");
}

static int Definite(const POINT *p, int n, int x, int y, int Winding, int *Inside)
{
    int i, w = 0, c = 0;

    for (i = 0; i < n; i++)
    {
        POINT a = p[i], b = p[(i + 1) % n];
        int dir = 1;
        double lo, hi, t0, t1, xa, xb;

        if (a.y == b.y)
            continue;
        if (a.y > b.y)
        {
            POINT t = a;
            a = b;
            b = t;
            dir = -1;
        }
        if (y < a.y || y >= b.y)
            continue;
        t0 = max((double)(y - 1), a.y);
        t1 = min((double)(y + 1), b.y);
        xa = a.x + (t0 - a.y) * (b.x - a.x) / (b.y - a.y);
        xb = a.x + (t1 - a.y) * (b.x - a.x) / (b.y - a.y);
        lo = min(xa, xb) - 1.5;
        hi = max(xa, xb) + 1.5;
        if (x >= lo && x <= hi)
            return 0;
        if (x > hi)
        {
            w += dir;
            c++;
        }
    }
    *Inside = Winding ? w != 0 : c & 1;
    return 1;
}

static VOID TestRandom(VOID)
{
    int Round, Wrong[2] = { 0 }, Twice = 0, Rops = 0, Checked = 0;
    LONG Before = Allocations();

    for (Round = 0; Round < 2000; Round++)
    {
        POINT apt[9];
        int n = 3 + Random(6), i, x, y, In, Winding = Round & 1;
        BYTE Rop = Round & 2 ? R2_XORPEN : R2_COPYPEN;

        for (i = 0; i < n; i++)
        {
            apt[i].x = Random(W);
            apt[i].y = Random(H);
        }
        Fill(apt, n, Winding ? WINDING : ALTERNATE, Rop);
        Rops += BadRop;
        for (y = 0; y < H; y++)
            for (x = 0; x < W; x++)
            {
                if (Pixels[y][x] > 1)
                    Twice++;
                if (Definite(apt, n, x, y, Winding, &In))
                {
                    Checked++;
                    if (In != (Pixels[y][x] != 0))
                        Wrong[Winding]++;
                }
            }
    }
    HOST_CHECK_MSG(Checked > 1000000, "enough pixels were away from the edges");
    HOST_CHECK_MSG(Wrong[0] == 0, "alternate pixels are right (%d wrong)", Wrong[0]);
    HOST_CHECK_MSG(Wrong[1] == 0, "winding pixels are right (%d wrong)", Wrong[1]);
    HOST_CHECK_MSG(Twice == 0, "no pixel is filled twice");
    HOST_CHECK_MSG(Rops == 0, "the raster operation of the DC is used");
    HOST_CHECK_MSG(Allocations() == Before, "no edges are left after random polygons");
}

static VOID TestDriver(VOID)
{
    POINT apt[] = { { 1, 1 }, { 9, 1 }, { 9, 9 } };

    DriverModes = FP_WINDINGMODE;
    Fill(apt, 3, WINDING, R2_XORPEN);
    Check("the driver gets the winding mode and the mix", "driver fill mode 2 mix 707;");
    Fill(apt, 3, ALTERNATE, R2_COPYPEN);
    Check("a driver without the alternate mode is not asked", "");
    HOST_CHECK_MSG(Spans != 0 && BadRop == 0, "and GDI fills instead");
    DriverModes = FP_ALTERNATEMODE;
    Fill(apt, 3, ALTERNATE, R2_COPYPEN);
    Check("the driver gets the alternate mode and the mix", "driver fill mode 1 mix d0d;");
    Fill(apt, 3, WINDING, R2_COPYPEN);
    Check("a driver without the winding mode is not asked", "");
    DriverModes = 0;
}

static VOID Outline(PDC pdc, const char *Name, const POINT *apt, int n, const char *Want)
{
    POINT aptCopy[8];

    memcpy(aptCopy, apt, n * sizeof(*apt));
    HOST_CHECK_MSG(IntGdiPolygon(pdc, aptCopy, n), "the polygon is outlined");
    Check(Name, Want);
}

static VOID TestWidePen(VOID)
{
    POINT apt[] = { { 1, 2 }, { 5, 2 }, { 5, 4 } };
    POINT Closed[] = { { 1, 2 }, { 5, 2 }, { 5, 4 }, { 1, 2 } };
    POINT Dot[] = { { 3, 3 }, { 3, 3 }, { 3, 3 } };
    BRUSH Null = { 0 }, Wide = { 0 }, Thin = { 0 };
    DC Dc = { 0 };

    RtlZeroMemory(&Attr, sizeof(Attr));
    Attr.jFillMode = ALTERNATE;
    Attr.jROP2 = R2_COPYPEN;
    SetScale(&Attr, 1);
    Null.flAttrs = BR_IS_NULL;
    Wide.lWidth = 3;
    Wide.ulPenStyle = PS_GEOMETRIC | PS_SOLID;
    Thin.lWidth = 1;
    Dc.pdcattr = &Attr;
    Dc.dclevel.pSurface = &Screen;
    Dc.dclevel.pbrFill = &Null;
    Dc.dclevel.pbrLine = &Wide;
    Outline(&Dc, "a wide pen at the surface origin", apt, 3, "stroke 6:1,2 2:5,2 3:5,4;");
    Dc.ptlDCOrig.x = 100;
    Dc.ptlDCOrig.y = 50;
    Outline(&Dc, "the DC origin is not part of the path", apt, 3, "stroke 6:1,2 2:5,2 3:5,4;");
    SetScale(&Attr, 2);
    Outline(&Dc, "points are transformed once", apt, 3, "stroke 6:2,4 2:10,4 3:10,8;");
    Outline(&Dc, "a polygon the caller closed has no empty last line", Closed, 4, "stroke 6:2,4 2:10,4 3:10,8;");
    Outline(&Dc, "a polygon of one place keeps one line", Dot, 3, "stroke 6:6,6 3:6,6;");
    HOST_CHECK_MSG(PathsAlive == 0, "no path stays alive");
    FailPath = 1;
    HOST_CHECK_MSG(!IntGdiPolygon(&Dc, apt, 3), "a path that cannot be created fails the polygon");
    FailPath = 0;
    Log[0] = 0;
    apt[0].x = 1;
    apt[0].y = 2;
    apt[1].x = 5;
    apt[1].y = 2;
    apt[2].x = 5;
    apt[2].y = 4;
    Dc.dclevel.pbrLine = &Thin;
    Outline(&Dc, "a thin pen draws at the DC origin", apt, 3, "line 102,54-110,54;line 110,54-110,58;line 110,58-102,54;");
}

int main(void)
{
    TestNested();
    TestRandom();
    TestDriver();
    TestWidePen();
    return HOST_CHECK_DONE();
}
