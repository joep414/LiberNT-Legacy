/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The bits of a driver bitmap that only GDI draws in are used in place, others through a copy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/eng/devbmp.c"
#include <hostrt.h>

static PDEVOBJ Pdev;
static SURFACE Bitmap, Temporary;
static LONG Locks;
static ULONG Pixels[64 * 48];
static ULONG Copies, Temporaries;

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { Locks++; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { Locks--; }
BOOL APIENTRY EngIsSemaphoreOwnedByCurrentThread(HSEMAPHORE Semaphore) { return Locks > 0; }
VOID NTAPI GDIOBJ_vDeleteObject(POBJ Object) { HOST_CHECK(Object == &Temporary.BaseObject); Temporaries--; }

PSURFACE NTAPI
SURFACE_AllocSurface(USHORT Type, ULONG cx, ULONG cy, ULONG Format, ULONG Flags, ULONG Width, ULONG Size, PVOID Bits)
{
    HOST_CHECK(Type == STYPE_BITMAP && cx == 64 && cy == 48 && Format == BMF_32BPP);
    Temporaries++;
    RtlZeroMemory(&Temporary, sizeof(Temporary));
    Temporary.SurfObj.sizlBitmap.cx = cx;
    Temporary.SurfObj.sizlBitmap.cy = cy;
    Temporary.SurfObj.iBitmapFormat = Format;
    return &Temporary;
}

BOOL APIENTRY
EngCopyBits(SURFOBJ *Dest, SURFOBJ *Source, CLIPOBJ *Clip, XLATEOBJ *Xlate, RECTL *Rect, POINTL *Point)
{
    Copies++;
    return TRUE;
}

static BOOL APIENTRY
DriverCopyBits(SURFOBJ *Dest, SURFOBJ *Source, CLIPOBJ *Clip, XLATEOBJ *Xlate, RECTL *Rect, POINTL *Point)
{
    Copies++;
    return TRUE;
}

static void
Run(USHORT Type, FLONG Hooks, BOOL InPlace)
{
    PPDEVOBJ Locked = NULL;
    PSURFACE Bits;

    RtlZeroMemory(&Bitmap, sizeof(Bitmap));
    Bitmap.flags = DRIVER_CREATED_SURFACE | Hooks;
    Bitmap.SurfObj.iType = Type;
    Bitmap.SurfObj.pvScan0 = Type == STYPE_BITMAP ? Pixels : NULL;
    Bitmap.SurfObj.dhsurf = (DHSURF)(ULONG_PTR)0x55;
    Bitmap.SurfObj.hdev = (HDEV)&Pdev;
    Bitmap.SurfObj.sizlBitmap.cx = 64;
    Bitmap.SurfObj.sizlBitmap.cy = 48;
    Bitmap.SurfObj.iBitmapFormat = BMF_32BPP;
    InitializeListHead(&Bitmap.leDeviceBitmap);
    Copies = Temporaries = 0;

    Bits = DEVBMP_psurfAcquireBits(&Bitmap, TRUE, &Locked);
    HOST_CHECK_MSG(Bits == (InPlace ? &Bitmap : &Temporary), "type %u hooks %x: in place is %d", Type, (unsigned)Hooks, Bits == &Bitmap);
    HOST_CHECK_MSG(Locked == &Pdev && Locks == 1, "the bitmap cannot leave the driver meanwhile");
    HOST_CHECK(DEVBMP_bReleaseBits(&Bitmap, Bits, TRUE, Locked));
    HOST_CHECK_MSG(Copies == (InPlace ? 0 : 2) && Temporaries == 0 && Locks == 0, "type %u hooks %x: %u copies", Type, (unsigned)Hooks, (unsigned)Copies);
}

int main(void)
{
    Pdev.pfn.CopyBits = DriverCopyBits;
    Run(STYPE_BITMAP, 0, TRUE);
    Run(STYPE_BITMAP, HOOK_COPYBITS, FALSE);
    Run(STYPE_BITMAP, HOOK_SYNCHRONIZE, FALSE);
    Run(STYPE_DEVBITMAP, 0, FALSE);
    Run(STYPE_DEVBITMAP, HOOK_COPYBITS, FALSE);
    return HOST_CHECK_DONE();
}
