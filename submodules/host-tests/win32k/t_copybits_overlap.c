/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     EngCopyBits moves an overlapping area of one surface through a complex clip intact
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/clip.c"
#include "subsystems/win/win32k/gdi/eng/copybits.c"
#include "subsystems/win/win32k/gdi/eng/sort.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>

#define W 24
#define H 24

static BYTE Pixels[W * H], Expected[W * H];
static SURFACE Screen;

BOOL APIENTRY IntEngBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                           RECTL *prclTrg, POINTL *pptlSrc, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush, ROP4 Rop4)
{
    HOST_CHECK_MSG(FALSE, "EngCopyBits handed a bitmap copy to IntEngBitBlt");
    return FALSE;
}

VOID APIENTRY IntEngSynchronizeSurface(SURFOBJ *pso, RECTL *prcl)
{
}

/* One rectangle is copied as memmove copies: rows and pixels in the order that keeps its own overlap intact */
static BOOLEAN CopyOneRect(PBLTINFO Info)
{
    LONG Width = Info->DestRect.right - Info->DestRect.left;
    LONG Height = Info->DestRect.bottom - Info->DestRect.top;
    LONG y;

    for (y = 0; y < Height; y++)
    {
        LONG Row = Info->DestRect.top <= Info->SourcePoint.y ? y : Height - 1 - y;
        memmove((BYTE *)Info->DestSurface->pvScan0 + (Info->DestRect.top + Row) * Info->DestSurface->lDelta +
                    Info->DestRect.left,
                (BYTE *)Info->SourceSurface->pvScan0 + (Info->SourcePoint.y + Row) * Info->SourceSurface->lDelta +
                    Info->SourcePoint.x,
                Width);
    }
    return TRUE;
}

DIB_FUNCTIONS DibFunctionsForBitmapFormat[BMF_8RLE + 1];

/* Move the area made of Rects by (dx, dy) inside one surface, clipped to the destination rectangles */
static VOID Move(const char *Name, const RECTL *Rects, ULONG Count, LONG dx, LONG dy)
{
    XCLIPOBJ Clip;
    RECTL Dest, Bounds, Copy[8];
    POINTL Src;
    LONG x, y;
    ULONG i;

    for (i = 0; i < W * H; i++)
        Pixels[i] = (BYTE)(i * 7 + i / W);
    memcpy(Expected, Pixels, sizeof(Pixels));
    Bounds = Rects[0];
    for (i = 0; i < Count; i++)
    {
        Bounds.left = min(Bounds.left, Rects[i].left);
        Bounds.top = min(Bounds.top, Rects[i].top);
        Bounds.right = max(Bounds.right, Rects[i].right);
        Bounds.bottom = max(Bounds.bottom, Rects[i].bottom);
    }
    for (i = 0; i < Count; i++)
        for (y = Rects[i].top; y < Rects[i].bottom; y++)
            for (x = Rects[i].left; x < Rects[i].right; x++)
                Expected[y * W + x] = Pixels[(y - dy) * W + (x - dx)];

    memcpy(Copy, Rects, Count * sizeof(RECTL));
    RtlZeroMemory(&Clip, sizeof(Clip));
    Clip.Rects = Copy;
    Clip.RectCount = Count;
    Clip.iDirection = CD_ANY;
    Clip.iDComplexity = DC_COMPLEX;
    Clip.rclBounds = Bounds;
    Dest = Bounds;
    Src.x = Bounds.left - dx;
    Src.y = Bounds.top - dy;
    EngCopyBits(&Screen.SurfObj, &Screen.SurfObj, (CLIPOBJ *)&Clip, NULL, &Dest, &Src);
    HOST_CHECK_MSG(memcmp(Pixels, Expected, sizeof(Pixels)) == 0, "%s: the moved area is not what it was before the move",
                   Name);
}

int main(void)
{
    /* Two bands, as a region holds them, with a notch so that they are separate rectangles */
    static const RECTL Stacked[] = { { 4, 4, 14, 8 }, { 4, 8, 10, 12 }, { 12, 8, 14, 12 } };
    static const RECTL Side[] = { { 4, 6, 8, 12 }, { 9, 6, 13, 12 } };

    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_BitBltSrcCopy = CopyOneRect;
    Screen.SurfObj.iType = STYPE_BITMAP;
    Screen.SurfObj.iBitmapFormat = BMF_8BPP;
    Screen.SurfObj.sizlBitmap.cx = W;
    Screen.SurfObj.sizlBitmap.cy = H;
    Screen.SurfObj.pvScan0 = Screen.SurfObj.pvBits = Pixels;
    Screen.SurfObj.lDelta = W;

    Move("down", Stacked, 3, 0, 3);
    Move("up", Stacked, 3, 0, -3);
    Move("down and right", Stacked, 3, 2, 3);
    Move("up and left", Stacked, 3, -2, -3);
    Move("right", Side, 2, 3, 0);
    Move("left", Side, 2, -3, 0);
    return HOST_CHECK_DONE();
}
