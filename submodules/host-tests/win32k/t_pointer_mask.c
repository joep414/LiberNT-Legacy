/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display driver gets the AND and XOR halves of the mask of every pointer without alpha, and alpha only if it takes it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/mouse.c"
#include <hostrt.h>

#define MASK_HANDLE ((HBITMAP)1)
#define COLOR_HANDLE ((HBITMAP)2)
#define NEW_HANDLE ((HBITMAP)3)

EXLATEOBJ gexloTrivial;
static PDEVOBJ Pdev;
static DC Dc;
static LFONT Font;
static SURFACE Screen, Mask, Color, New;
static ULONG NewBits[16], ColorBits[16], Calls, References, Created, Deleted;
static BOOL FailCreate;
static ULONG Hidden;
UCHAR gajBitsPerFormat[11] = { 0, 1, 4, 8, 16, 24, 32, 4, 8, 0, 0 };

PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ hobj, UCHAR objt) { return &Dc.BaseObject; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) { }
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE hsem) { }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE hsem) { }
BOOLEAN NTAPI InbvCheckDisplayOwnership(VOID) { return FALSE; }
VOID NTAPI EXLATEOBJ_vInitialize(PEXLATEOBJ pexlo, PALETTE *ppalSrc, PALETTE *ppalDst, COLORREF crSrcBackColor, COLORREF crDstBackColor, COLORREF crDstForeColor) { }
VOID NTAPI EXLATEOBJ_vCleanup(PEXLATEOBJ pexlo) { }

PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ hobj, DWORD objt)
{
    if (hobj == NULL)
        return NULL;
    References++;
    return hobj == MASK_HANDLE ? &Mask.BaseObject : hobj == COLOR_HANDLE ? &Color.BaseObject : &New.BaseObject;
}

VOID NTAPI GDIOBJ_vDereferenceObject(POBJ pobj)
{
    References--;
}

HBITMAP APIENTRY EngCreateBitmap(SIZEL sizl, LONG lWidth, ULONG iFormat, ULONG fl, PVOID pvBits)
{
    if (FailCreate)
        return NULL;
    HOST_CHECK(sizl.cx == 32 && sizl.cy == 16 && lWidth == 4 && iFormat == BMF_1BPP);
    HOST_CHECK((fl & BMF_TOPDOWN) && !(fl & BMF_NOZEROINIT));
    RtlZeroMemory(NewBits, sizeof(NewBits));
    New.SurfObj = (SURFOBJ){ .sizlBitmap = sizl, .iBitmapFormat = iFormat, .lDelta = lWidth, .pvScan0 = NewBits };
    New.BaseObject.hHmgr = NEW_HANDLE;
    Created++;
    return NEW_HANDLE;
}

BOOL APIENTRY EngDeleteSurface(HSURF hsurf)
{
    HOST_CHECK(hsurf == (HSURF)NEW_HANDLE);
    Deleted++;
    return TRUE;
}

BOOL APIENTRY IntEngCopyBits(SURFOBJ *psoDest, SURFOBJ *psoSource, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prclDest, POINTL *pptlSource)
{
    LONG y;

    HOST_CHECK(prclDest->left == 0 && prclDest->top == 0 && prclDest->right == 32 && prclDest->bottom == 8);
    HOST_CHECK(pptlSource->x == 0 && pptlSource->y == 0);
    for (y = prclDest->top; y < prclDest->bottom; y++)
        RtlCopyMemory((PBYTE)psoDest->pvScan0 + y * psoDest->lDelta, (PBYTE)psoSource->pvScan0 + y * psoSource->lDelta, 4);
    return TRUE;
}

static ULONG APIENTRY
SetPointerShape(SURFOBJ *pso, SURFOBJ *psoMask, SURFOBJ *psoColor, XLATEOBJ *pxlo, LONG xHot, LONG yHot, LONG x, LONG y, RECTL *prcl, FLONG fl)
{
    LONG i, Height = psoColor ? psoColor->sizlBitmap.cy : 8;

    Calls++;
    HOST_CHECK((psoMask == NULL) == !!(fl & SPS_ALPHA));
    if (psoMask != NULL)
    {
        HOST_CHECK_MSG(psoMask->sizlBitmap.cy == 2 * Height, "a mask of %d lines came with a pointer of %d", (int)psoMask->sizlBitmap.cy, (int)Height);
        for (i = 0; i < psoMask->sizlBitmap.cy; i++)
            HOST_CHECK(((ULONG *)psoMask->pvScan0)[i] == (i < Height ? 0x01010101u * (i + 1) : psoColor ? 0 : 0x01010101u * (i + 1)));
    }
    return SPS_ACCEPT_NOEXCLUDE;
}

static VOID APIENTRY
MovePointer(SURFOBJ *pso, LONG x, LONG y, RECTL *prcl)
{
    HOST_CHECK(x == -1);
    Hidden++;
}

static VOID
Shape(HBITMAP hbmMask, LONG MaskHeight, HBITMAP hbmColor, FLONG fl, ULONG ExpectedCalls, ULONG ExpectedCreated)
{
    static ULONG Bits[16];
    LONG i;

    for (i = 0; i < 16; i++)
        Bits[i] = 0x01010101u * (i + 1);
    if (MaskHeight == 16 && hbmColor)
        RtlZeroMemory(&Bits[8], 32);
    Mask.SurfObj = (SURFOBJ){ .sizlBitmap = { 32, MaskHeight }, .iBitmapFormat = BMF_1BPP, .lDelta = 4, .pvScan0 = Bits };
    Color.SurfObj = (SURFOBJ){ .sizlBitmap = { 32, 8 }, .iBitmapFormat = BMF_32BPP, .lDelta = 128, .pvScan0 = ColorBits };
    Calls = Created = Deleted = 0;
    GreSetPointerShape(NULL, hbmMask, hbmColor, 3, 3, 20, 20, fl);
    HOST_CHECK_MSG(Calls == ExpectedCalls, "%u driver call(s)", Calls);
    HOST_CHECK(Created == ExpectedCreated && Deleted == Created);
    HOST_CHECK_MSG(References == 0, "%u reference(s) left", References);
}

int
main(void)
{
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE;
    Dc.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    Dc.dctype = DCTYPE_DIRECT;
    Dc.dclevel.plfnt = &Font;
    Dc.ppdev = &Pdev;
    Screen.SurfObj.hdev = (HDEV)&Pdev;
    Pdev.pSurface = &Screen;
    Pdev.DriverFunctions.SetPointerShape = SetPointerShape;
    Pdev.pfnMovePointer = MovePointer;

    Shape(MASK_HANDLE, 8, COLOR_HANDLE, 0, 1, 1);
    Shape(MASK_HANDLE, 16, COLOR_HANDLE, 0, 1, 0);
    Shape(MASK_HANDLE, 16, NULL, 0, 1, 0);
    Pdev.devinfo.flGraphicsCaps2 = GCAPS2_ALPHACURSOR;
    Shape(NULL, 8, COLOR_HANDLE, SPS_ALPHA, 1, 0);
    Shape(MASK_HANDLE, 16, NULL, 0, 1, 0);
    FailCreate = TRUE;
    Shape(MASK_HANDLE, 8, COLOR_HANDLE, 0, 0, 0);
    Pdev.devinfo.flGraphicsCaps2 = (FLONG)~GCAPS2_ALPHACURSOR;
    HOST_CHECK(Hidden == 0);
    Shape(NULL, 8, COLOR_HANDLE, SPS_ALPHA, 0, 0);
    HOST_CHECK_MSG(Hidden == 1, "the last pointer of the driver stays on the screen");
    Shape(MASK_HANDLE, 8, COLOR_HANDLE, 0, 0, 0);
    return HOST_CHECK_DONE();
}
