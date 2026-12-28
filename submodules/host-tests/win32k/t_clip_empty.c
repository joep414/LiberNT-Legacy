/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A DC whose clip region is empty draws nothing, and is not taken for one without clipping
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/clip.c"
#include "subsystems/win/win32k/gdi/eng/offer.c"
#include "subsystems/win/win32k/gdi/eng/sort.c"
#include "subsystems/win/win32k/gdi/eng/stretchblt.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>

#define W 16
#define H 8

static BYTE Pixels[W * H], One[4];
static SURFACE Screen, Bitmap;
static XCLIPOBJ Clip;
static PDEVOBJ Device;

XCLIPOBJ gxcoTrivial = { { 0, { 0, 0, 0, 0 }, DC_TRIVIAL, FC_RECT, TC_RECTANGLES, 0 } };
DIB_FUNCTIONS DibFunctionsForBitmapFormat[BMF_8RLE + 1];

PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID)
{
    return NULL;
}

PVOID APIENTRY EngAllocMem(ULONG Flags, ULONG Size, ULONG Tag)
{
    return calloc(1, Size);
}

VOID APIENTRY EngFreeMem(PVOID Memory)
{
    free(Memory);
}

BOOL APIENTRY IntEngBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                           RECTL *prclTrg, POINTL *pptlSrc, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush, ROP4 Rop4)
{
    HOST_CHECK_MSG(FALSE, "a stretch became a plain copy");
    return FALSE;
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

static BOOLEAN StretchFill(SURFOBJ *DestSurf, SURFOBJ *SourceSurf, SURFOBJ *MaskSurf, SURFOBJ *PatternSurface,
                           RECTL *DestRect, RECTL *SourceRect, POINTL *MaskOrigin, BRUSHOBJ *Brush, POINTL *BrushOrigin,
                           XLATEOBJ *ColorTranslation, ROP4 Rop4, ULONG Mode, const RECTL *ClipRect, BOOLEAN FullSource)
{
    LONG x, y;

    for (y = max(DestRect->top, ClipRect->top); y < min(DestRect->bottom, ClipRect->bottom); y++)
        for (x = max(DestRect->left, ClipRect->left); x < min(DestRect->right, ClipRect->right); x++)
            Pixels[y * W + x] = 1;
    return TRUE;
}

/* As a display driver: one that is told there is no clipping does not look at the clip object any further */
static BOOL APIENTRY DeviceStretchBltROP(SURFOBJ *psoDest, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                                         COLORADJUSTMENT *pca, POINTL *pptlHTOrg, RECTL *prclDest, RECTL *prclSrc,
                                         POINTL *pptlMask, ULONG iMode, BRUSHOBJ *pbo, DWORD rop4)
{
    if (pco->iDComplexity != DC_TRIVIAL)
        return FALSE;
    return StretchFill(psoDest, psoSrc, NULL, NULL, prclDest, prclSrc, NULL, NULL, NULL, pxlo, rop4, iMode, prclDest, FALSE);
}

/* One pixel stretched over a row, as a theme draws a line, through a clip region of Count rectangles */
static ULONG Draw(const RECTL *Rects, ULONG Count)
{
    static const RECTL Empty;
    RECTL Bounds = Count ? Rects[0] : Empty, Dest = { 1, 3, 15, 4 }, Source = { 0, 0, 1, 1 };
    ULONG i, Drawn = 0;

    for (i = 1; i < Count; i++)
    {
        Bounds.left = min(Bounds.left, Rects[i].left);
        Bounds.top = min(Bounds.top, Rects[i].top);
        Bounds.right = max(Bounds.right, Rects[i].right);
        Bounds.bottom = max(Bounds.bottom, Rects[i].bottom);
    }
    memset(Pixels, 0, sizeof(Pixels));
    IntEngUpdateClipRegion(&Clip, Count, Rects, &Bounds);
    HOST_CHECK(IntEngStretchBlt(&Screen.SurfObj, &Bitmap.SurfObj, NULL, (CLIPOBJ *)&Clip, NULL, NULL, &Dest, &Source, NULL,
                                NULL, NULL, COLORONCOLOR, ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY), FALSE));
    for (i = 0; i < W * H; i++)
        Drawn += Pixels[i];
    return Drawn;
}

int main(void)
{
    static const RECTL All[] = { { 0, 0, W, H } }, Part[] = { { 4, 0, 10, H } };
    static const RECTL Two[] = { { 2, 2, 5, 6 }, { 8, 2, 12, 6 } };
    ULONG i;

    IntEngInitClipObj(&Clip);
    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_StretchBlt = StretchFill;
    Screen.SurfObj.iType = Bitmap.SurfObj.iType = STYPE_BITMAP;
    Screen.SurfObj.iBitmapFormat = Bitmap.SurfObj.iBitmapFormat = BMF_8BPP;
    Screen.SurfObj.sizlBitmap.cx = Screen.SurfObj.lDelta = W;
    Screen.SurfObj.sizlBitmap.cy = H;
    Screen.SurfObj.pvScan0 = Screen.SurfObj.pvBits = Pixels;
    Bitmap.SurfObj.sizlBitmap.cx = Bitmap.SurfObj.sizlBitmap.cy = 1;
    Bitmap.SurfObj.lDelta = 4;
    Bitmap.SurfObj.pvScan0 = Bitmap.SurfObj.pvBits = One;

    Device.DriverFunctions.StretchBltROP = DeviceStretchBltROP;
    Screen.SurfObj.hdev = (HDEV)&Device;

    for (i = 0; i < 2; i++)
    {
        Screen.flags = i ? HOOK_STRETCHBLTROP : 0;
        HOST_CHECK(Draw(All, 1) == 14);
        HOST_CHECK(Draw(Part, 1) == 6);
        HOST_CHECK(Draw(Two, 2) == 7);
        HOST_CHECK(Draw(NULL, 0) == 0);
        HOST_CHECK_MSG(Clip.iDComplexity != DC_TRIVIAL, "an empty clip region is marked as no clipping");
        HOST_CHECK(Draw(Part, 1) == 6);
    }
    IntEngFreeClipResources(&Clip);
    return HOST_CHECK_DONE();
}
