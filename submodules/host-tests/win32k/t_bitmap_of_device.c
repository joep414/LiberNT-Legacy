/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A bitmap of the device of a DC can be selected, read and copied at every color depth of the device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/ntgdi/dibobj.c"
#include <hostrt.h>
#include <stdlib.h>
#include "bitmap_compatible.h"
#include "bitmap_of_device.h"

static DC Dc;
static PDEVOBJ Device, Other;
static SURFACE Source, Target;
static TEXTOBJ Font;
static DWORD SourceBits[4] = { 0x00000000, 0xff204060, 0x80ff8000, 0x01ffffff }, TargetBits[4];
PPALETTE appalSurfaceDefault[11];
UCHAR gajBitsPerFormat[11] = { 0, 1, 4, 8, 16, 24, 32, 4, 8, 0, 0 };

PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ Handle, UCHAR Type)
{
    return (PGDIOBJ)&Dc;
}

PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ Handle, DWORD Type)
{
    return Handle == (HGDIOBJ)3 ? (PGDIOBJ)&Target : (PGDIOBJ)&Source;
}

VOID NTAPI GDIOBJ_vUnlockObject(POBJ Object)
{
}

VOID NTAPI GDIOBJ_vDereferenceObject(POBJ Object)
{
}

VOID NTAPI GDIOBJ_vReferenceObjectByPointer(POBJ Object)
{
}

VOID APIENTRY EngSetLastError(ULONG Error)
{
}

PSURFACE DEVBMP_psurfAcquireBits(PSURFACE Surface, BOOLEAN Read, PPDEVOBJ *Locked)
{
    *Locked = NULL;
    return Surface;
}

BOOLEAN DEVBMP_bReleaseBits(PSURFACE Surface, PSURFACE Bits, BOOLEAN Write, PPDEVOBJ Locked)
{
    return TRUE;
}

HBITMAP APIENTRY GreCreateBitmapEx(ULONG Width, ULONG Height, ULONG WidthBytes, ULONG Format, USHORT Flags, ULONG Size,
                                   PVOID Bits, FLONG Surface)
{
    RtlZeroMemory(&Target, sizeof(Target));
    Target.SurfObj.iBitmapFormat = Format;
    Target.SurfObj.pvBits = TargetBits;
    Target.SurfObj.cjBits = sizeof(TargetBits);
    Target.flags = Surface;
    *(PPALETTE *)&Target.ppal = appalSurfaceDefault[Format];
    return (HBITMAP)3;
}

static INT Read(HBITMAP Handle)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 2, 2, 1, 32, BI_RGB } };

    return GreGetDIBitsInternal((HDC)1, Handle, 0, 0, NULL, &Info, DIB_RGB_COLORS, 0, sizeof(Info));
}

static VOID Check(const char *Case, ULONG Format, PPDEVOBJ Owner, ULONG Depth, BOOL Expected)
{
    BOOL Selected, Copied;
    INT Lines;

    Device.gdiinfo.cBitsPixel = Depth;
    Source.SurfObj.iBitmapFormat = Format;
    Source.SurfObj.hdev = (HDEV)Owner;
    *(PPALETTE *)&Source.ppal = appalSurfaceDefault[Format];

    Selected = DC_bIsBitmapCompatible(&Dc, &Source);
    Lines = Read((HBITMAP)2);
    HOST_CHECK_MSG(Selected == Expected && (Lines != 0) == Expected, "%s, %u bpp device: selected %d, %d lines read", Case,
                   (unsigned)Depth, Selected, Lines);

    RtlZeroMemory(TargetBits, sizeof(TargetBits));
    HOST_CHECK(BITMAP_CopyBitmap((HBITMAP)2) == (HBITMAP)3);
    Copied = DC_bIsBitmapCompatible(&Dc, &Target);
    Lines = Read((HBITMAP)3);
    HOST_CHECK_MSG(Copied == Expected && (Lines != 0) == Expected, "copy of %s, %u bpp device: selected %d, %d lines read", Case,
                   (unsigned)Depth, Copied, Lines);
    HOST_CHECK(!memcmp(TargetBits, SourceBits, sizeof(TargetBits)) && Target.ppal == Source.ppal);
}

int main(void)
{
    static PALETTE Defaults[11];
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(appalSurfaceDefault); i++)
        appalSurfaceDefault[i] = &Defaults[i];
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE;
    Dc.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    Dc.dclevel.plfnt = (PVOID)&Font;
    Dc.ppdev = &Device;
    Source.flags = API_BITMAP;
    Source.SurfObj.sizlBitmap.cx = Source.SurfObj.sizlBitmap.cy = 2;
    Source.SurfObj.lDelta = 8;
    Source.SurfObj.pvBits = SourceBits;
    Source.SurfObj.cjBits = sizeof(SourceBits);

    Check("a 32 bpp bitmap of the device", BMF_32BPP, &Device, 16, TRUE);
    Check("a 32 bpp bitmap of the device", BMF_32BPP, &Device, 32, TRUE);
    Check("a 16 bpp bitmap of the device", BMF_16BPP, &Device, 32, TRUE);
    Check("a 32 bpp bitmap of no device", BMF_32BPP, NULL, 16, FALSE);
    Check("a 32 bpp bitmap of no device", BMF_32BPP, NULL, 32, TRUE);
    Check("a 4 bpp bitmap of no device", BMF_4BPP, NULL, 32, FALSE);
    Check("a 32 bpp bitmap of another device", BMF_32BPP, &Other, 16, FALSE);
    Check("a mask of no device", BMF_1BPP, NULL, 16, TRUE);
    return HOST_CHECK_DONE();
}
