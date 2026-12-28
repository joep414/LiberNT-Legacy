/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A bitmap gets a new iUniq whenever its pixels change, so that display drivers may cache it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/ntgdi/dclife.c"
#include "subsystems/win/win32k/gdi/ntgdi/bitmaps.c"
#include "subsystems/win/win32k/gdi/ntgdi/dibobj.c"
#include <hostrt.h>

#define TARGET ((HBITMAP)(ULONG_PTR)0x1234)
#define SOURCE ((HBITMAP)(ULONG_PTR)0x5678)

LONG giUniqueSurface = 100;
PALETTE gpalBGR;
UCHAR gajBitsPerFormat[11] = { 0, 1, 4, 8, 16, 24, 32, 4, 8, 0, 0 };

static DC TargetDc, SourceDc;
static DC_ATTR Attributes;
static SURFACE Target, Source;
static PALETTE Palette;
static ULONG Pixels[4 * 4], Written[4 * 4];
static BOOL CopySucceeds;

PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ Handle, DWORD Type) { return (PGDIOBJ)(Handle == TARGET ? &Target : &Source); }
VOID NTAPI GDIOBJ_vReferenceObjectByPointer(POBJ Object) { }
VOID NTAPI GDIOBJ_vDereferenceObject(POBJ Object) { }
BOOL NTAPI GreDeleteObject(HGDIOBJ Handle) { return TRUE; }
VOID APIENTRY EngSetLastError(ULONG Error) { }
BOOLEAN DEVBMP_bIsDriverBitmap(PSURFACE Surface) { return FALSE; }
PPDEVOBJ DEVBMP_ppdevLockBitmap(PSURFACE Surface) { return NULL; }
VOID DEVBMP_vUnlockBitmap(PPDEVOBJ Device) { }
PSURFACE DEVBMP_psurfAcquireBits(PSURFACE Surface, BOOLEAN Read, PPDEVOBJ *Device) { return Surface; }
BOOLEAN DEVBMP_bReleaseBits(PSURFACE Surface, PSURFACE Bits, BOOLEAN Write, PPDEVOBJ Device) { return TRUE; }
PPALETTE NTAPI PALETTE_AllocPalette(ULONG Mode, ULONG Colors, const PALETTEENTRY *Entries, FLONG Red, FLONG Green, FLONG Blue) { return &Palette; }
VOID NTAPI EXLATEOBJ_vInitialize(PEXLATEOBJ Object, PALETTE *From, PALETTE *To, COLORREF Back, COLORREF DestBack, COLORREF Fore) { }
VOID NTAPI EXLATEOBJ_vCleanup(PEXLATEOBJ Object) { }

VOID NTAPI GDIOBJ_vUnlockObject(POBJ Object) { }
ULONG FASTCALL BitmapFormat(ULONG Bits, ULONG Compression) { return BMF_32BPP; }

PSURFACE NTAPI
SURFACE_AllocSurface(USHORT Type, ULONG cx, ULONG cy, ULONG Format, ULONG Flags, ULONG Width, ULONG Size, PVOID Bits)
{
    Source.SurfObj.hsurf = (HSURF)SOURCE;
    return &Source;
}

BOOL APIENTRY
IntEngCopyBits(SURFOBJ *Dest, SURFOBJ *From, CLIPOBJ *Clip, XLATEOBJ *Xlate, RECTL *Rect, POINTL *Point)
{
    return CopySucceeds;
}

static ULONG LastTarget, LastSource;

static void
Expect(const char *Case, BOOL Changed)
{
    HOST_CHECK_MSG((Target.SurfObj.iUniq != LastTarget) == Changed, "%s: the number went from %u to %u", Case,
                   (unsigned)LastTarget, (unsigned)Target.SurfObj.iUniq);
    HOST_CHECK_MSG(Source.SurfObj.iUniq == LastSource, "%s: the source has a new number", Case);
    HOST_CHECK_MSG(Target.SurfObj.iUniq != Source.SurfObj.iUniq && Target.SurfObj.iUniq != 0, "%s: the number is not unique", Case);
    LastTarget = Target.SurfObj.iUniq;
}

static void
InitSurface(PSURFACE Surface, ULONG *Bits, ULONG Number)
{
    Surface->flags = API_BITMAP;
    Surface->SurfObj.iUniq = Number;
    Surface->SurfObj.iBitmapFormat = BMF_32BPP;
    Surface->SurfObj.sizlBitmap.cx = Surface->SurfObj.sizlBitmap.cy = 4;
    Surface->SurfObj.pvScan0 = Surface->SurfObj.pvBits = Bits;
    Surface->SurfObj.lDelta = 16;
    *(PPALETTE *)&Surface->ppal = &Palette;
}

static void
InitDc(PDC Dc, PSURFACE Surface)
{
    Dc->dctype = DCTYPE_MEMORY;
    Dc->pdcattr = &Attributes;
    Dc->dclevel.pSurface = Surface;
}

int main(void)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), 4, 4, 1, 32, BI_RGB}};

    InitSurface(&Target, Pixels, LastTarget = 7);
    InitSurface(&Source, Written, LastSource = 8);
    InitDc(&TargetDc, &Target);
    InitDc(&SourceDc, &Source);

    DC_vFinishBlit(&TargetDc, &SourceDc);
    Expect("a drawing from another bitmap", TRUE);
    DC_vFinishBlit(&TargetDc, NULL);
    Expect("a drawing without a source", TRUE);
    DC_vFinishRead(&TargetDc);
    Expect("a read pixel", FALSE);
    TargetDc.dclevel.pSurface = NULL;
    DC_vFinishBlit(&TargetDc, NULL);
    Expect("a context without a bitmap", FALSE);

    HOST_CHECK(NtGdiSetBitmapBits(TARGET, sizeof(Written), (PBYTE)Written) == sizeof(Written));
    Expect("SetBitmapBits", TRUE);
    HOST_CHECK(NtGdiSetBitmapBits(TARGET, 0, (PBYTE)Written) == 0);
    Expect("SetBitmapBits without bits", FALSE);

    CopySucceeds = TRUE;
    HOST_CHECK(IntSetDIBits(&TargetDc, TARGET, 0, 4, Written, sizeof(Written), &Info, DIB_RGB_COLORS) == 4);
    Expect("SetDIBits", TRUE);
    return HOST_CHECK_DONE();
}
