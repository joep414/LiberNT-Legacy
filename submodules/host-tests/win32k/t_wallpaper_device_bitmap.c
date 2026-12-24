/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The scaled wallpaper is kept in a bitmap of the display driver when the driver makes one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/desktop.c"
#include <hostrt.h>

#define SCREEN_DC    ((HDC)1)
#define WALLPAPER_DC ((HDC)2)
#define OLD_BITMAP   ((HBITMAP)0x99)
#define MAX_BITMAPS  16

SPIVALUES gspv;

static PDEVOBJ Pdev;
static DC Dc;
static SURFACE Surface;
static LFONT Font;
static BOOL DriverBitmaps, DriverFails, DeviceBlitFails;
static struct { BOOL Live, Device, Filled; ULONG Bits; HBITMAP Handle; } Bitmaps[MAX_BITMAPS];
static HBITMAP Selected[16];
static ULONG BitmapCount, DcCount, ScreenBlits, Stretches;
static BOOL LastFromDevice, LastFilled;

static ULONG Index(HBITMAP hbm) { return (ULONG)(ULONG_PTR)hbm - 0x100; }

static HBITMAP NewBitmap(BOOL Device)
{
    HOST_CHECK(BitmapCount < MAX_BITMAPS);
    Bitmaps[BitmapCount].Live = TRUE;
    Bitmaps[BitmapCount].Device = Device;
    Bitmaps[BitmapCount].Bits = Pdev.gdiinfo.cBitsPixel;
    return (HBITMAP)(ULONG_PTR)(0x100 + BitmapCount++);
}

static ULONG LiveBitmaps(void)
{
    ULONG i, Count = 0;

    for (i = 0; i < BitmapCount; i++)
        Count += Bitmaps[i].Live;
    return Count;
}

BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
PVOID NTAPI GDIOBJ_LockObject(HGDIOBJ Object, UCHAR Type) { return &Dc; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ Object) { }
PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ Object, DWORD Type)
{
    return Type == GDI_OBJECT_TYPE_BITMAP ? (PGDIOBJ)&Surface : NULL;
}
VOID NTAPI GDIOBJ_vDereferenceObject(POBJ Object) { }
BOOL NTAPI GreSetObjectOwner(HGDIOBJ Object, ULONG Owner) { return TRUE; }

BOOL NTAPI GreDeleteObject(HGDIOBJ Object)
{
    HOST_CHECK(Index(Object) < BitmapCount && Bitmaps[Index(Object)].Live);
    Bitmaps[Index(Object)].Live = FALSE;
    return TRUE;
}

HBITMAP NTAPI GreCreateBitmap(ULONG cx, ULONG cy, ULONG Planes, ULONG Bpp, PVOID Bits)
{
    HOST_CHECK(cx == 1024 && cy == 768 && Bpp == Pdev.gdiinfo.cBitsPixel);
    return NewBitmap(FALSE);
}

ULONG FASTCALL BitmapFormat(ULONG Bits, ULONG Compression) { return Compression != BI_RGB ? 0 : Bits == 32 ? BMF_32BPP : BMF_8BPP; }

HBITMAP DEVBMP_hbmCreateCompatible(PPDEVOBJ ppdev, LONG cx, LONG cy, ULONG Format, PBOOLEAN Failed)
{
    HOST_CHECK(ppdev == &Pdev && cx == 1024 && cy == 768 && Format == BitmapFormat(Pdev.gdiinfo.cBitsPixel, BI_RGB));
    *Failed = DriverFails;
    return DriverBitmaps && !DriverFails ? NewBitmap(TRUE) : NULL;
}

HDC APIENTRY NtGdiCreateCompatibleDC(HDC hdc) { return (HDC)(ULONG_PTR)(3 + DcCount++); }
BOOL APIENTRY NtGdiDeleteObjectApp(HANDLE Object) { DcCount--; return TRUE; }
BOOL FASTCALL IntGdiDeleteDC(HDC hdc, BOOL Force) { DcCount--; return TRUE; }
int FASTCALL GreSetStretchBltMode(HDC hdc, int Mode) { return Mode; }

HBITMAP APIENTRY NtGdiSelectBitmap(HDC hdc, HBITMAP hbm)
{
    HBITMAP Old = Selected[(ULONG_PTR)hdc] ? Selected[(ULONG_PTR)hdc] : OLD_BITMAP;

    HOST_CHECK(hbm == OLD_BITMAP || Bitmaps[Index(hbm)].Live);
    Selected[(ULONG_PTR)hdc] = hbm;
    return Old;
}

BOOL APIENTRY NtGdiStretchBlt(HDC hdc, INT x, INT y, INT cx, INT cy, HDC hdcSrc, INT xSrc, INT ySrc, INT cxSrc,
                              INT cySrc, DWORD Rop, DWORD Color)
{
    HOST_CHECK(hdc != SCREEN_DC && hdcSrc == WALLPAPER_DC);
    HOST_CHECK(!Bitmaps[Index(Selected[(ULONG_PTR)hdc])].Device);
    Bitmaps[Index(Selected[(ULONG_PTR)hdc])].Filled = TRUE;
    Stretches++;
    return TRUE;
}

BOOL APIENTRY NtGdiBitBlt(HDC hdc, INT x, INT y, INT cx, INT cy, HDC hdcSrc, INT xSrc, INT ySrc, DWORD Rop,
                          DWORD Color, FLONG Flags)
{
    ULONG Source = Index(Selected[(ULONG_PTR)hdcSrc]);

    HOST_CHECK(Bitmaps[Source].Live);
    if (hdc != SCREEN_DC)
    {
        if (DeviceBlitFails)
            return FALSE;
        Bitmaps[Index(Selected[(ULONG_PTR)hdc])].Filled = Bitmaps[Source].Filled;
        return TRUE;
    }
    ScreenBlits++;
    HOST_CHECK_MSG(Bitmaps[Source].Bits == Pdev.gdiinfo.cBitsPixel, "a %u bpp wallpaper goes to a %u bpp screen",
                   (unsigned)Bitmaps[Source].Bits, (unsigned)Pdev.gdiinfo.cBitsPixel);
    LastFromDevice = Bitmaps[Source].Device;
    LastFilled = Bitmaps[Source].Filled;
    return TRUE;
}

static void Run(BOOL FromDevice)
{
    ULONG i;

    ScreenBlits = Stretches = 0;
    for (i = 1; i <= 3; i++)
    {
        HOST_CHECK(IntDrawScaledWallpaper(SCREEN_DC, WALLPAPER_DC, 0, 0, 1024, 768, 0, 0, 640, 480));
        HOST_CHECK(ScreenBlits == i);
        HOST_CHECK(LastFilled);
        HOST_CHECK(LastFromDevice == FromDevice);
    }
    HOST_CHECK(Stretches == 1);
    HOST_CHECK(LiveBitmaps() == 1);
    HOST_CHECK(DcCount == 0);
    IntFreeScaledWallpaper();
    HOST_CHECK(LiveBitmaps() == 0);
    BitmapCount = 0;
    RtlZeroMemory(Bitmaps, sizeof(Bitmaps));
}

/* A full-screen program changes the color depth of the display and gives it back */
static void RunDepthChange(void)
{
    static const ULONG Depths[] = { 32, 8, 8, 32, 32 };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Depths); i++)
    {
        Pdev.gdiinfo.cBitsPixel = Depths[i];
        HOST_CHECK(IntDrawScaledWallpaper(SCREEN_DC, WALLPAPER_DC, 0, 0, 1024, 768, 0, 0, 640, 480));
        HOST_CHECK(LastFilled);
    }
    IntFreeScaledWallpaper();
    HOST_CHECK(LiveBitmaps() == 0);
    BitmapCount = 0;
    RtlZeroMemory(Bitmaps, sizeof(Bitmaps));
}

int main(void)
{
    Pdev.gdiinfo.cBitsPixel = 32;
    Dc.ppdev = &Pdev;
    Dc.BaseObject.hHmgr = (HGDIOBJ)GDILoObjType_LO_DC_TYPE;
    Dc.dclevel.plfnt = &Font;
    Font.BaseObject.hHmgr = (HGDIOBJ)GDILoObjType_LO_FONT_TYPE;

    Run(FALSE);
    DriverBitmaps = TRUE;
    Run(TRUE);
    RunDepthChange();
    DeviceBlitFails = TRUE;
    Run(FALSE);
    DeviceBlitFails = FALSE;
    DriverFails = TRUE;
    Run(FALSE);
    return HOST_CHECK_DONE();
}
