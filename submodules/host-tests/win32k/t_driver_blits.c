/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display drivers get the drawing calls they hook, with the arguments the display driver interface promises
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/clip.c"
#include "subsystems/win/win32k/gdi/eng/offer.c"
#include "subsystems/win/win32k/gdi/eng/sort.c"
#include "subsystems/win/win32k/gdi/eng/stretchblt.c"
#include "subsystems/win/win32k/gdi/eng/transblt.c"
#include "subsystems/win/win32k/gdi/eng/alphablend.c"
#include "subsystems/win/win32k/gdi/eng/gradient.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>

#define W 100
#define H 80

static SURFACE Screen, Picture, Mask, Copy;
static PDEVOBJ Device;
static ULONG Pixels[W * H], Bits[40 * 30];
static char Log[128];
static RECTL Dest, Source;
static CLIPOBJ Clip;
static BOOL Refuse;
static THREADINFO Thread;
static enum { KEEP, HAND_BACK, HAND_BACK_OTHER_TARGET, HAND_BACK_HALVES, DRAW_ANOTHER } Habit;

PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID)
{
    return &Thread;
}

XCLIPOBJ gxcoTrivial = { { 0, { MINLONG, MINLONG, MAXLONG, MAXLONG }, DC_TRIVIAL, FC_RECT, TC_RECTANGLES, 0 } };
DIB_FUNCTIONS DibFunctionsForBitmapFormat[BMF_8RLE + 1];
UCHAR gajBitsPerFormat[11] = { 0, 1, 4, 8, 16, 24, 32, 4, 8, 0, 0 };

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

static BOOL Note(const char *What, CLIPOBJ *pco, const RECTL *prclDest, const RECTL *prclSrc)
{
    strcat(Log, What);
    HOST_CHECK_MSG(pco != NULL, "%s: no clip object", What);
    if (pco != NULL)
        Clip = *pco;
    Dest = *prclDest;
    if (prclSrc != NULL)
        Source = *prclSrc;
    return !Refuse;
}

static BOOL APIENTRY DriverStretch(SURFOBJ *psoDest, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                                   COLORADJUSTMENT *pca, POINTL *pptlHTOrg, RECTL *prclDest, RECTL *prclSrc,
                                   POINTL *pptlMask, ULONG iMode)
{
    HOST_CHECK_MSG(pptlHTOrg != NULL, "DrvStretchBlt: no halftone origin");
    HOST_CHECK(psoMask == NULL || (pptlMask != NULL && pptlMask->x == 3 && pptlMask->y == 4));
    HOST_CHECK(iMode == HALFTONE);
    if (!Note(psoMask ? "stretch with a mask;" : "stretch;", pco, prclDest, prclSrc))
        return FALSE;
    switch (Habit)
    {
        case HAND_BACK:
            return EngStretchBlt(psoDest, psoSrc, psoMask, pco, pxlo, pca, pptlHTOrg, prclDest, prclSrc, pptlMask, iMode);
        case HAND_BACK_OTHER_TARGET:
        {
            RECTL To = *prclDest, From = *prclSrc;
            return EngStretchBltROP(&Copy.SurfObj, psoSrc, psoMask, pco, pxlo, pca, pptlHTOrg, &To, &From, pptlMask, iMode,
                                    NULL, ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY));
        }
        case HAND_BACK_HALVES:
        {
            LONG Middle = (prclDest->left + prclDest->right) / 2, From = (prclSrc->left + prclSrc->right) / 2;
            RECTL Left = *prclDest, Right = *prclDest, LeftFrom = *prclSrc, RightFrom = *prclSrc;
            Left.right = Right.left = Middle;
            LeftFrom.right = RightFrom.left = From;
            return EngStretchBlt(psoDest, psoSrc, NULL, pco, pxlo, pca, pptlHTOrg, &Left, &LeftFrom, NULL, iMode) &&
                   EngStretchBlt(psoDest, psoSrc, NULL, pco, pxlo, pca, pptlHTOrg, &Right, &RightFrom, NULL, iMode);
        }
        case DRAW_ANOTHER:
            return EngStretchBlt(&Copy.SurfObj, &Mask.SurfObj, NULL, pco, pxlo, pca, pptlHTOrg, prclDest, prclSrc, NULL, iMode);
        default:
            return TRUE;
    }
}

static BOOL APIENTRY DriverStretchRop(SURFOBJ *psoDest, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                                      COLORADJUSTMENT *pca, POINTL *pptlHTOrg, RECTL *prclDest, RECTL *prclSrc,
                                      POINTL *pptlMask, ULONG iMode, BRUSHOBJ *pbo, DWORD rop4)
{
    HOST_CHECK_MSG(pptlHTOrg != NULL, "DrvStretchBltROP: no halftone origin");
    return Note(rop4 == ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY) ? "rop copy;" : "rop;", pco, prclDest, prclSrc);
}

static BOOL APIENTRY DriverTransparent(SURFOBJ *psoDst, SURFOBJ *psoSrc, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prclDst,
                                       RECTL *prclSrc, ULONG iTransColor, ULONG ulReserved)
{
    return Note("transparent;", pco, prclDst, prclSrc);
}

static BOOL APIENTRY DriverBlend(SURFOBJ *psoDest, SURFOBJ *psoSrc, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prclDest,
                                 RECTL *prclSrc, BLENDOBJ *pBlendObj)
{
    if (!Note("blend;", pco, prclDest, prclSrc))
        return FALSE;
    return Habit == HAND_BACK ? EngAlphaBlend(psoDest, psoSrc, pco, pxlo, prclDest, prclSrc, pBlendObj) : TRUE;
}

static BOOL APIENTRY DriverGradient(SURFOBJ *psoDest, CLIPOBJ *pco, XLATEOBJ *pxlo, TRIVERTEX *pVertex, ULONG nVertex,
                                    PVOID pMesh, ULONG nMesh, RECTL *prclExtents, POINTL *pptlDitherOrg, ULONG ulMode)
{
    return Note("gradient;", pco, prclExtents, NULL);
}

static BOOLEAN EngineStretch(SURFOBJ *DestSurf, SURFOBJ *SourceSurf, SURFOBJ *MaskSurf, SURFOBJ *PatternSurface,
                             RECTL *DestRect, RECTL *SourceRect, POINTL *MaskOrigin, BRUSHOBJ *Brush, POINTL *BrushOrigin,
                             XLATEOBJ *ColorTranslation, ULONG Mode, ROP4 Rop4, const RECTL *ClipRect, BOOLEAN StraightNearOne)
{
    strcat(Log, "engine;");
    HOST_CHECK(ClipRect->left >= 0 && ClipRect->top >= 0 && ClipRect->right <= W && ClipRect->bottom <= H);
    Dest = *DestRect;
    Source = *SourceRect;
    return TRUE;
}

static BOOLEAN EngineTransparent(SURFOBJ *DestSurf, SURFOBJ *SourceSurf, RECTL *DestRect, RECTL *SourceRect,
                                 XLATEOBJ *ColorTranslation, ULONG iTransColor)
{
    strcat(Log, "engine;");
    HOST_CHECK(DestRect->left >= 0 && DestRect->top >= 0 && DestRect->right <= W && DestRect->bottom <= H);
    Dest = *DestRect;
    Source = *SourceRect;
    return TRUE;
}

static BOOLEAN EngineBlend(SURFOBJ *DestSurf, SURFOBJ *SourceSurf, RECTL *DestRect, RECTL *SourceRect,
                           const RECTL *OrigDestRect, XLATEOBJ *ColorTranslation, BLENDOBJ *BlendObj)
{
    strcat(Log, "engine;");
    HOST_CHECK(DestRect->left >= 0 && DestRect->top >= 0 && DestRect->right <= W && DestRect->bottom <= H);
    return TRUE;
}

static BOOLEAN Same(const RECTL *a, LONG l, LONG t, LONG r, LONG b)
{
    return a->left == l && a->top == t && a->right == r && a->bottom == b;
}

#define CHECK_RECT(Name, Rect, l, t, r, b) \
    HOST_CHECK_MSG(Same(&(Rect), l, t, r, b), "%s: " #Rect " is (%d,%d)-(%d,%d)", Name, (int)(Rect).left, (int)(Rect).top, \
                   (int)(Rect).right, (int)(Rect).bottom)

static VOID Check(const char *Name, BOOL Result, const char *Want)
{
    HOST_CHECK_MSG(Result, "%s: failed", Name);
    HOST_CHECK_MSG(strcmp(Log, Want) == 0, "%s: did \"%s\", should do \"%s\"", Name, Log, Want);
    Log[0] = 0;
}

static VOID Init(SURFACE *Surface, LONG cx, LONG cy, PVOID pv, HDEV hdev, FLONG Flags)
{
    static ULONG_PTR Handle;

    Surface->SurfObj.hsurf = (HSURF)++Handle;
    Surface->SurfObj.iType = STYPE_BITMAP;
    Surface->SurfObj.iBitmapFormat = BMF_32BPP;
    Surface->SurfObj.sizlBitmap.cx = cx;
    Surface->SurfObj.sizlBitmap.cy = cy;
    Surface->SurfObj.pvScan0 = Surface->SurfObj.pvBits = pv;
    Surface->SurfObj.lDelta = cx * 4;
    Surface->SurfObj.hdev = hdev;
    Surface->flags = Flags;
}

static BOOL Stretch(SURFACE *To, SURFACE *From, SURFACE *With, CLIPOBJ *pco, RECTL d, RECTL s, ROP4 Rop4)
{
    POINTL MaskOrigin = { 3, 4 };

    return IntEngStretchBlt(&To->SurfObj, &From->SurfObj, With ? &With->SurfObj : NULL, pco, NULL, NULL, &d, &s,
                            With ? &MaskOrigin : NULL, NULL, NULL, HALFTONE, Rop4, FALSE);
}

static VOID TestStretch(VOID)
{
    const ROP4 Copy = ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY), Invert = ROP4_FROM_INDEX(R3_OPINDEX_SRCINVERT);
    const RECTL d = { 10, 10, 90, 70 }, s = { 0, 0, 40, 30 };
    CLIPOBJ Part = { 0, { 33, 21, 34, 60 }, DC_RECT, FC_RECT, TC_RECTANGLES, 0 };

    Screen.flags = HOOK_STRETCHBLT;
    Check("DrvStretchBlt alone, a copy", Stretch(&Screen, &Picture, NULL, NULL, d, s, Copy), "stretch;");
    Check("DrvStretchBlt alone, another operation", Stretch(&Screen, &Picture, NULL, NULL, d, s, Invert), "engine;");
    Check("DrvStretchBlt alone, a mask", Stretch(&Screen, &Picture, &Mask, NULL, d, s, ROP4_MASK), "stretch with a mask;");

    Screen.flags = HOOK_STRETCHBLTROP;
    Check("DrvStretchBltROP alone, a copy", Stretch(&Screen, &Picture, NULL, NULL, d, s, Copy), "rop copy;");
    Check("DrvStretchBltROP alone, a mask", Stretch(&Screen, &Picture, &Mask, NULL, d, s, ROP4_MASK), "rop;");

    Screen.flags = HOOK_STRETCHBLT | HOOK_STRETCHBLTROP;
    Check("both, a copy", Stretch(&Screen, &Picture, NULL, NULL, d, s, Copy), "stretch;");
    HOST_CHECK(Clip.iDComplexity == DC_TRIVIAL);
    Check("both, another operation", Stretch(&Screen, &Picture, NULL, NULL, d, s, Invert), "rop;");

    Check("clipped", Stretch(&Screen, &Picture, NULL, &Part, d, s, Copy), "stretch;");
    CHECK_RECT("clipped", Dest, 10, 10, 90, 70);
    CHECK_RECT("clipped", Source, 0, 0, 40, 30);
    HOST_CHECK(Clip.iDComplexity == DC_RECT && Same(&Clip.rclBounds, 33, 21, 34, 60));

    Check("mirrored", Stretch(&Screen, &Picture, NULL, &Part, (RECTL){ 90, 10, 10, 70 }, s, Copy), "stretch;");
    CHECK_RECT("mirrored", Dest, 90, 10, 10, 70);
    CHECK_RECT("mirrored", Source, 0, 0, 40, 30);
    Check("mirrored source", Stretch(&Screen, &Picture, NULL, NULL, d, (RECTL){ 0, 30, 40, 0 }, Copy), "stretch;");
    CHECK_RECT("mirrored source", Dest, 10, 70, 90, 10);
    CHECK_RECT("mirrored source", Source, 0, 0, 40, 30);

    Check("beyond the screen", Stretch(&Screen, &Picture, NULL, NULL, (RECTL){ -50, 10, 150, 95 }, s, Copy), "stretch;");
    CHECK_RECT("beyond the screen", Dest, -50, 10, 150, 95);
    CHECK_RECT("beyond the screen", Source, 0, 0, 40, 30);
    HOST_CHECK(Clip.iDComplexity == DC_RECT);
    CHECK_RECT("beyond the screen", Clip.rclBounds, 0, 10, 100, 80);

    Check("beyond the picture", Stretch(&Screen, &Picture, NULL, NULL, (RECTL){ 0, 0, 30, 20 }, (RECTL){ -5, 0, 45, 30 }, Copy), "engine;");

    Refuse = TRUE;
    Check("refused", Stretch(&Screen, &Picture, NULL, &Part, d, s, Copy), "stretch;engine;");
    CHECK_RECT("refused", Dest, 10, 10, 90, 70);
    CHECK_RECT("refused", Source, 0, 0, 40, 30);
    Refuse = FALSE;

    Check("from a bitmap of the driver", Stretch(&Picture, &Screen, NULL, NULL, (RECTL){ 0, 0, 40, 30 }, (RECTL){ 0, 0, W, H }, Copy), "stretch;");
    Screen.SurfObj.iType = STYPE_DEVICE;
    Check("from the device", Stretch(&Picture, &Screen, NULL, NULL, (RECTL){ 0, 0, 40, 30 }, (RECTL){ 0, 0, W, H }, Copy), "engine;");
    Screen.SurfObj.iType = STYPE_BITMAP;
}

static VOID TestTransparent(VOID)
{
    CLIPOBJ Part = { 0, { 50, 0, 100, 80 }, DC_RECT, FC_RECT, TC_RECTANGLES, 0 };
    RECTL d = { 0, 0, 100, 60 }, s = { 0, 0, 40, 30 };

    Screen.flags = HOOK_TRANSPARENTBLT;
    Check("transparent, clipped", IntEngTransparentBlt(&Screen.SurfObj, &Picture.SurfObj, &Part, NULL, &d, &s, 0, 0), "transparent;");
    CHECK_RECT("transparent, clipped", Dest, 0, 0, 100, 60);
    CHECK_RECT("transparent, clipped", Source, 0, 0, 40, 30);

    Check("transparent, clipped, by the engine", EngTransparentBlt(&Screen.SurfObj, &Picture.SurfObj, &Part, NULL, &d, &s, 0, 0), "engine;");
    CHECK_RECT("transparent, clipped, by the engine", Dest, 50, 0, 100, 60);
    CHECK_RECT("transparent, clipped, by the engine", Source, 20, 0, 40, 30);

    d.right = 200;
    Check("transparent, beyond the screen", IntEngTransparentBlt(&Screen.SurfObj, &Picture.SurfObj, NULL, NULL, &d, &s, 0, 0), "transparent;");
    HOST_CHECK(Clip.iDComplexity == DC_RECT);
    CHECK_RECT("transparent, beyond the screen", Clip.rclBounds, 0, 0, 100, 60);
    Screen.flags = 0;
    Check("transparent, beyond the screen, no driver", IntEngTransparentBlt(&Screen.SurfObj, &Picture.SurfObj, NULL, NULL, &d, &s, 0, 0), "engine;");
    Screen.flags = HOOK_TRANSPARENTBLT;

    s.right = 45;
    Check("transparent, beyond the picture", IntEngTransparentBlt(&Screen.SurfObj, &Picture.SurfObj, &Part, NULL, &d, &s, 0, 0), "engine;");
}

static VOID TestBlend(VOID)
{
    BLENDOBJ Blend = { { AC_SRC_OVER, 0, 128, 0 } };
    RECTL d = { -10, 0, 70, 60 }, s = { 0, 0, 40, 30 };

    Screen.flags = HOOK_ALPHABLEND;
    Check("blend, beyond the screen", IntEngAlphaBlend(&Screen.SurfObj, &Picture.SurfObj, NULL, NULL, &d, &s, &Blend), "blend;");
    CHECK_RECT("blend, beyond the screen", Dest, -10, 0, 70, 60);
    HOST_CHECK(Clip.iDComplexity == DC_RECT);
    CHECK_RECT("blend, beyond the screen", Clip.rclBounds, 0, 0, 70, 60);
    d.left = 70;
    d.right = 10;
    Check("blend, reversed", IntEngAlphaBlend(&Screen.SurfObj, &Picture.SurfObj, NULL, NULL, &d, &s, &Blend), "engine;");
}

static VOID TestGradient(VOID)
{
    TRIVERTEX Vertices[2] = { { 0, 0 }, { 0, 0 } };
    GRADIENT_RECT Mesh = { 0, 1 };
    RECTL Extents = { 0, 0, 10, 10 };
    POINTL Origin = { 0, 0 };

    Screen.flags = HOOK_GRADIENTFILL;
    Check("gradient", IntEngGradientFill(&Screen.SurfObj, (CLIPOBJ *)&gxcoTrivial, NULL, Vertices, 2, &Mesh, 1, &Extents, &Origin, GRADIENT_FILL_RECT_H), "gradient;");
    Screen.SurfObj.iBitmapFormat = BMF_8BPP;
    Check("gradient with a palette", IntEngGradientFill(&Screen.SurfObj, (CLIPOBJ *)&gxcoTrivial, NULL, Vertices, 2, &Mesh, 1, &Extents, &Origin, GRADIENT_FILL_RECT_H), "");
    Screen.SurfObj.iBitmapFormat = BMF_32BPP;
}

static VOID Offer(const char *Name, BOOL Blend, FLONG Hooks, int What, RECTL d, const char *Want, ULONG Outcome)
{
    BLENDOBJ BlendObj = { { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA } };
    RECTL s = { 0, 0, 40, 30 };
    DRIVER_OFFER Offer;
    ULONG Got;

    Screen.flags = Hooks;
    Habit = What;
    IntEngBeginOffer(&Offer, Picture.SurfObj.hsurf);
    HOST_CHECK(Thread.pDriverOffer == &Offer);
    Got = IntEngEndOffer(&Offer, Blend
        ? IntEngAlphaBlend(&Screen.SurfObj, &Picture.SurfObj, NULL, NULL, &d, &s, &BlendObj)
        : IntEngStretchBlt(&Screen.SurfObj, &Picture.SurfObj, NULL, NULL, NULL, NULL, &d, &s, NULL, NULL, NULL, HALFTONE,
                           ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY), FALSE));
    HOST_CHECK(Thread.pDriverOffer == NULL);
    HOST_CHECK_MSG(Got == Outcome, "%s: outcome %u, should be %u", Name, (unsigned)Got, (unsigned)Outcome);
    Check(Name, TRUE, Want);
    Habit = KEEP;
}

static VOID TestOffers(VOID)
{
    const RECTL d = { 10, 10, 90, 70 }, Same = { 10, 10, 50, 40 };

    Offer("offered, drawn", FALSE, HOOK_STRETCHBLT, KEEP, d, "stretch;", DRIVER_STRETCH_DRAWN);
    Offer("offered, drawn by the other call", FALSE, HOOK_STRETCHBLTROP, KEEP, d, "rop copy;", DRIVER_STRETCH_DRAWN);
    Offer("offered, handed back", FALSE, HOOK_STRETCHBLT, HAND_BACK, d, "stretch;", DRIVER_STRETCH_REFUSED);
    Offer("offered, handed back for a copy of the screen", FALSE, HOOK_STRETCHBLT, HAND_BACK_OTHER_TARGET, d, "stretch;", DRIVER_STRETCH_REFUSED);
    Offer("offered, handed back in halves", FALSE, HOOK_STRETCHBLT, HAND_BACK_HALVES, d, "stretch;engine;engine;", DRIVER_STRETCH_DRAWN_BY_CPU);
    Offer("offered, drawn after another picture", FALSE, HOOK_STRETCHBLT, DRAW_ANOTHER, d, "stretch;engine;", DRIVER_STRETCH_DRAWN);
    Offer("offered, not hooked", FALSE, 0, KEEP, d, "", DRIVER_STRETCH_REFUSED);
    Offer("offered, nothing to stretch", FALSE, HOOK_STRETCHBLT, KEEP, Same, "", DRIVER_STRETCH_REFUSED);
    Refuse = TRUE;
    Offer("offered, failed", FALSE, HOOK_STRETCHBLT, KEEP, d, "stretch;", DRIVER_STRETCH_REFUSED);
    Offer("offered blend, failed", TRUE, HOOK_ALPHABLEND, KEEP, d, "blend;", DRIVER_STRETCH_REFUSED);
    Refuse = FALSE;
    Offer("offered blend, drawn", TRUE, HOOK_ALPHABLEND, KEEP, d, "blend;", DRIVER_STRETCH_DRAWN);
    Offer("offered blend, handed back", TRUE, HOOK_ALPHABLEND, HAND_BACK, d, "blend;", DRIVER_STRETCH_REFUSED);
    Offer("offered blend, not hooked", TRUE, 0, KEEP, d, "", DRIVER_STRETCH_REFUSED);

    {
        BLENDOBJ BlendObj = { { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA } };
        RECTL To = d, From = { 0, 0, 40, 30 };
        DRIVER_OFFER Other;

        Screen.flags = 0;
        IntEngBeginOffer(&Other, Picture.SurfObj.hsurf);
        Check("the pointer during an offer", IntEngAlphaBlend(&Screen.SurfObj, &Mask.SurfObj, NULL, NULL, &To, &From, &BlendObj), "engine;");
        HOST_CHECK(IntEngEndOffer(&Other, TRUE) == DRIVER_STRETCH_DRAWN);
    }

    Screen.flags = HOOK_STRETCHBLT;
    Habit = HAND_BACK;
    Check("handed back without an offer", Stretch(&Screen, &Picture, NULL, NULL, d, (RECTL){ 0, 0, 40, 30 },
          ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY)), "stretch;engine;");
    Habit = KEEP;
}

int main(void)
{
    ULONG i;

    for (i = 0; i <= BMF_8RLE; i++)
    {
        DibFunctionsForBitmapFormat[i].DIB_StretchBlt = EngineStretch;
        DibFunctionsForBitmapFormat[i].DIB_TransparentBlt = EngineTransparent;
        DibFunctionsForBitmapFormat[i].DIB_AlphaBlend = EngineBlend;
    }
    Device.DriverFunctions.StretchBlt = DriverStretch;
    Device.DriverFunctions.StretchBltROP = DriverStretchRop;
    Device.DriverFunctions.TransparentBlt = DriverTransparent;
    Device.DriverFunctions.AlphaBlend = DriverBlend;
    Device.DriverFunctions.GradientFill = DriverGradient;
    Init(&Screen, W, H, Pixels, (HDEV)&Device, 0);
    Init(&Picture, 40, 30, Bits, NULL, 0);
    Init(&Mask, 40, 30, Bits, NULL, 0);
    Init(&Copy, W, H, Pixels, NULL, 0);

    TestStretch();
    TestTransparent();
    TestBlend();
    TestGradient();
    TestOffers();
    return HOST_CHECK_DONE();
}
