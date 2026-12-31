/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The 32 bpp picture of a layered window can be selected into a DC at every color depth of the screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/user/ntuser/layered.c"
#include <hostrt.h>

#define PICTURE_HANDLE ((HBITMAP)1)

static PDEVOBJ Pdev;
static MDEVOBJ Mdev;
PMDEVOBJ gpmdev = &Mdev;
static DC Dc;
static LFONT Font;
static SURFACE Source, Picture;
static LRD_PROP Prop;
ATOM AtomLayer = 1;
static ULONG Created;
UCHAR gajBitsPerFormat[] = { 0, 1, 4, 8, 16, 24, 32 };

BOOL NTAPI DC_bIsBitmapCompatible(PDC pdc, PSURFACE psurf);

PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ hobj, UCHAR objt) { return &Dc.BaseObject; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) { }
PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ hobj, DWORD objt) { return hobj == PICTURE_HANDLE ? &Picture.BaseObject : NULL; }
VOID NTAPI GDIOBJ_vDereferenceObject(POBJ pobj) { }
VOID NTAPI SURFACE_vSetPalette(PSURFACE psurf, PPALETTE ppal) { }
BOOL NTAPI GreSetObjectOwner(HGDIOBJ hobj, ULONG ulOwner) { return TRUE; }
HANDLE FASTCALL UserGetProp(PWND pWnd, ATOM Atom, BOOLEAN SystemProp) { return &Prop; }
BOOL FASTCALL IntCompositionIsEnabled(VOID) { return FALSE; }
DWORD FASTCALL IntGetWindowDisplayAffinity(PWND pWnd) { return WDA_NONE; }
BOOL FASTCALL IntCompositionCopySurface(PSURFACE psurfDst, PSURFACE psurfSrc, const RECTL *prcl) { return TRUE; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }

HBITMAP NTAPI
GreCreateBitmapEx(ULONG nWidth, ULONG nHeight, ULONG cjWidthBytes, ULONG iFormat, USHORT fjBitmap, ULONG cjSizeImage, PVOID pvBits, FLONG flags)
{
    RtlZeroMemory(&Picture, sizeof(Picture));
    Picture.flags = API_BITMAP | flags;
    Picture.SurfObj.iBitmapFormat = iFormat;
    Created++;
    return PICTURE_HANDLE;
}

static VOID
Run(ULONG Depth)
{
    SIZE Size = { 40, 30 };
    WND Wnd = { .ExStyle = WS_EX_LAYERED };

    Pdev.gdiinfo.cBitsPixel = Depth;
    Source.SurfObj.iBitmapFormat = BMF_32BPP;
    Source.SurfObj.sizlBitmap = (SIZEL){ Size.cx, Size.cy };
    Source.hSecure = (HANDLE)1;

    /* UpdateLayeredWindow with a DIB section */
    Created = 0;
    HOST_CHECK(IntLayeredCreatePictureBitmap(NULL, &Size) == PICTURE_HANDLE && Created == 1);
    HOST_CHECK_MSG(DC_bIsBitmapCompatible(&Dc, &Picture), "%u bpp screen: a new picture cannot be selected", Depth);

    /* The compositor stops */
    Created = 0;
    RtlZeroMemory(&Prop, sizeof(Prop));
    Prop.UpdateLayered = TRUE;
    IntLayeredKeepPicture(&Wnd, &Source);
    HOST_CHECK(Prop.hbmPicture == PICTURE_HANDLE && Created == 1);
    HOST_CHECK_MSG(DC_bIsBitmapCompatible(&Dc, &Picture), "%u bpp screen: a kept picture cannot be selected", Depth);
}

int
main(void)
{
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE;
    Dc.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    Dc.dctype = DCTYPE_MEMORY;
    Dc.dclevel.plfnt = &Font;
    Dc.dclevel.pSurface = &Source;
    Dc.ppdev = &Pdev;
    Mdev.ppdevGlobal = &Pdev;

    Run(32);
    Run(16);
    Run(8);
    return HOST_CHECK_DONE();
}
