/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     EngBitBlt works on surfaces whose bits only the driver can reach, and EngPaint asks for no needless mask
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/engmisc.c"
static inline unsigned char _rotr8(unsigned char Value, unsigned char Shift) { Shift &= 7; return (unsigned char)((Value >> Shift) | (Value << ((8 - Shift) & 7))); }
#include "subsystems/win/win32k/gdi/eng/bitblt.c"
#include "subsystems/win/win32k/gdi/eng/paint.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>

#define SIZE 32

static BYTE VideoA[SIZE * SIZE], VideoB[SIZE * SIZE], SystemBits[SIZE * SIZE], Want[SIZE * SIZE];
static SURFACE ManagedA, ManagedB, Memory;
static PDEVOBJ Device;
static ULONG TemporaryBitmaps;
static ROP4 DriverRop;
static POINTL BrushOrigin;

/* The driver keeps the bits of its surfaces in dhsurf */
static BYTE *Row(SURFOBJ *pso, LONG y)
{
    return (pso->pvScan0 ? (BYTE *)pso->pvScan0 + y * pso->lDelta : (BYTE *)pso->dhsurf + y * SIZE);
}

static BOOL APIENTRY DriverCopyBits(SURFOBJ *psoDest, SURFOBJ *psoSrc, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prcl, POINTL *pptl)
{
    LONG y;

    HOST_CHECK(prcl->left >= 0 && prcl->top >= 0 && prcl->right <= psoDest->sizlBitmap.cx && prcl->bottom <= psoDest->sizlBitmap.cy);
    for (y = prcl->top; y < prcl->bottom; y++)
        memmove(Row(psoDest, y) + prcl->left, Row(psoSrc, pptl->y + y - prcl->top) + pptl->x, prcl->right - prcl->left);
    return TRUE;
}

static BOOL APIENTRY DriverBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prclTrg,
                                  POINTL *pptlSrc, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush, ROP4 rop4)
{
    DriverRop = rop4;
    return TRUE;
}

static BOOLEAN ColorFill(SURFOBJ *pso, RECTL *prcl, ULONG iColor)
{
    LONG y;

    HOST_CHECK(pso->pvScan0 != NULL);
    for (y = prcl->top; pso->pvScan0 != NULL && y < prcl->bottom; y++)
        memset(Row(pso, y) + prcl->left, iColor, prcl->right - prcl->left);
    return TRUE;
}

static BOOLEAN CopySource(PBLTINFO Info)
{
    LONG y;

    HOST_CHECK(Info->DestSurface->pvScan0 != NULL && Info->SourceSurface->pvScan0 != NULL);
    for (y = Info->DestRect.top; Info->DestSurface->pvScan0 && Info->SourceSurface->pvScan0 && y < Info->DestRect.bottom; y++)
        memmove(Row(Info->DestSurface, y) + Info->DestRect.left,
                Row(Info->SourceSurface, Info->SourcePoint.y + y - Info->DestRect.top) + Info->SourcePoint.x,
                Info->DestRect.right - Info->DestRect.left);
    return TRUE;
}

static BOOLEAN Blt(PBLTINFO Info)
{
    BrushOrigin.x = Info->DestRect.left - Info->BrushOrigin.x;
    BrushOrigin.y = Info->DestRect.top - Info->BrushOrigin.y;
    return TRUE;
}

DIB_FUNCTIONS DibFunctionsForBitmapFormat[BMF_8RLE + 1];
UCHAR gajBitsPerFormat[11] = { 0, 1, 4, 8, 16, 24, 32, 4, 8, 0, 0 };

SURFOBJ *NTAPI EBRUSHOBJ_psoMask(EBRUSHOBJ *pebo)
{
    return NULL;
}

SURFOBJ *NTAPI EBRUSHOBJ_psoPattern(EBRUSHOBJ *pebo)
{
    return NULL;
}

HBITMAP APIENTRY EngCreateBitmap(SIZEL sizl, LONG lWidth, ULONG iFormat, ULONG fl, PVOID pvBits)
{
    SURFACE *Surface = calloc(1, sizeof(*Surface) + lWidth * sizl.cy);

    Surface->SurfObj.iType = STYPE_BITMAP;
    Surface->SurfObj.iBitmapFormat = iFormat;
    Surface->SurfObj.sizlBitmap = sizl;
    Surface->SurfObj.pvScan0 = Surface->SurfObj.pvBits = Surface + 1;
    Surface->SurfObj.lDelta = lWidth;
    TemporaryBitmaps++;
    return (HBITMAP)Surface;
}

SURFOBJ *APIENTRY EngLockSurface(HSURF hsurf)
{
    return &((SURFACE *)hsurf)->SurfObj;
}

VOID APIENTRY EngUnlockSurface(SURFOBJ *pso)
{
}

BOOL APIENTRY EngDeleteSurface(HSURF hsurf)
{
    TemporaryBitmaps--;
    free(hsurf);
    return TRUE;
}

CLIPOBJ *APIENTRY EngCreateClip(VOID)
{
    return calloc(1, sizeof(XCLIPOBJ));
}

VOID APIENTRY EngDeleteClip(CLIPOBJ *pco)
{
    free(pco);
}

static VOID Init(SURFACE *Surface, BYTE *Video, BYTE *Pixels)
{
    Surface->SurfObj.iType = Video ? STYPE_DEVBITMAP : STYPE_BITMAP;
    Surface->SurfObj.iBitmapFormat = BMF_8BPP;
    Surface->SurfObj.sizlBitmap.cx = Surface->SurfObj.sizlBitmap.cy = SIZE;
    Surface->SurfObj.pvScan0 = Surface->SurfObj.pvBits = Pixels;
    Surface->SurfObj.lDelta = Pixels ? SIZE : 0;
    Surface->SurfObj.dhsurf = (DHSURF)Video;
    Surface->SurfObj.hdev = Video ? (HDEV)&Device : NULL;
    Surface->flags = Video ? HOOK_BITBLT | HOOK_COPYBITS : 0;
}

static VOID Reset(VOID)
{
    ULONG i;

    for (i = 0; i < SIZE * SIZE; i++)
    {
        VideoA[i] = (BYTE)(i * 7);
        VideoB[i] = (BYTE)(i * 13 + 1);
        SystemBits[i] = (BYTE)(i * 29 + 2);
    }
}

/* What a copy to Dest at r from Src at p leaves there */
static VOID Expect(const BYTE *Dest, const BYTE *Src, const RECTL *r, const POINTL *p, BYTE Color)
{
    LONG x, y;

    memcpy(Want, Dest, sizeof(Want));
    for (y = r->top; y < r->bottom; y++)
        for (x = r->left; x < r->right; x++)
            Want[y * SIZE + x] = Src ? Src[(p->y + y - r->top) * SIZE + p->x + x - r->left] : Color;
}

static VOID Check(const char *Name, BOOL Result, const BYTE *Got)
{
    HOST_CHECK_MSG(Result, "%s: failed", Name);
    HOST_CHECK_MSG(memcmp(Got, Want, sizeof(Want)) == 0, "%s: wrong pixels", Name);
    HOST_CHECK_MSG(TemporaryBitmaps == 0, "%s: leaked %lu bitmaps", Name, (unsigned long)TemporaryBitmaps);
    Reset();
}

int main(void)
{
    RECTL r = { 8, 4, 24, 12 }, Clipped = { 10, 5, 20, 9 };
    POINTL p = { 2, 3 }, ClippedPoint = { 4, 4 }, Origin = { 3, 1 };
    BRUSHOBJ Solid = { 7 }, Pattern = { 0xFFFFFFFF };
    CLIPOBJ Clip = { .rclBounds = { 10, 5, 20, 9 }, .iDComplexity = DC_RECT };
    BOOL Result;

    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_BitBltSrcCopy = CopySource;
    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_BitBlt = Blt;
    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_ColorFill = ColorFill;
    Device.DriverFunctions.CopyBits = DriverCopyBits;
    Device.DriverFunctions.BitBlt = DriverBitBlt;
    Init(&ManagedA, VideoA, NULL);
    Init(&ManagedB, VideoB, NULL);
    Init(&Memory, NULL, SystemBits);
    Reset();

    Expect(VideoA, NULL, &r, NULL, 7);
    Result = EngBitBlt(&ManagedA.SurfObj, NULL, NULL, NULL, NULL, &r, NULL, NULL, &Solid, &Origin, ROP4_MASKPAINT);
    Check("fill", Result, VideoA);

    Expect(VideoA, NULL, &Clipped, NULL, 7);
    Result = EngBitBlt(&ManagedA.SurfObj, NULL, NULL, &Clip, NULL, &r, NULL, NULL, &Solid, &Origin, ROP4_FROM_INDEX(R3_OPINDEX_PATCOPY));
    Check("clipped fill", Result, VideoA);

    Expect(VideoA, SystemBits, &r, &p, 0);
    Result = EngBitBlt(&ManagedA.SurfObj, &Memory.SurfObj, NULL, NULL, NULL, &r, &p, NULL, NULL, NULL, ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY));
    Check("copy from memory", Result, VideoA);

    Expect(SystemBits, VideoA, &Clipped, &ClippedPoint, 0);
    Result = EngBitBlt(&Memory.SurfObj, &ManagedA.SurfObj, NULL, &Clip, NULL, &r, &p, NULL, NULL, NULL, ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY));
    Check("clipped copy to memory", Result, SystemBits);

    Expect(VideoA, VideoB, &r, &p, 0);
    Result = EngBitBlt(&ManagedA.SurfObj, &ManagedB.SurfObj, NULL, NULL, NULL, &r, &p, NULL, NULL, NULL, ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY));
    Check("copy between device bitmaps", Result, VideoA);

    Expect(VideoA, VideoA, &r, &p, 0);
    Result = EngBitBlt(&ManagedA.SurfObj, &ManagedA.SurfObj, NULL, NULL, NULL, &r, &p, NULL, NULL, NULL, ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY));
    Check("overlapping copy", Result, VideoA);

    /* The pattern keeps its place relative to the surface */
    EngBitBlt(&ManagedA.SurfObj, NULL, NULL, NULL, NULL, &r, NULL, NULL, &Pattern, &Origin, ROP4_FROM_INDEX(R3_OPINDEX_PATCOPY));
    HOST_CHECK(BrushOrigin.x == 5 && BrushOrigin.y == 3);
    HOST_CHECK(TemporaryBitmaps == 0);

    /* Without DrvCopyBits nothing can be done, but nothing may be touched either */
    ManagedA.flags &= ~HOOK_COPYBITS;
    HOST_CHECK(!EngBitBlt(&ManagedA.SurfObj, &ManagedB.SurfObj, NULL, NULL, NULL, &r, &p, NULL, NULL, NULL, ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY)));
    HOST_CHECK(TemporaryBitmaps == 0);
    ManagedA.flags |= HOOK_COPYBITS;

    /* Transparent background mode, as FillRgn uses it */
    HOST_CHECK(EngPaint(&ManagedA.SurfObj, &Clip, &Solid, &Origin, R2_COPYPEN | (R2_NOP << 8)));
    HOST_CHECK(DriverRop == ROP4_FROM_INDEX(R3_OPINDEX_PATCOPY));
    HOST_CHECK(EngPaint(&ManagedA.SurfObj, &Clip, &Pattern, &Origin, R2_COPYPEN | (R2_NOP << 8)));
    HOST_CHECK(DriverRop == ROP4_MASKPAINT);

    return HOST_CHECK_DONE();
}
