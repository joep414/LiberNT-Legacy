/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wallpaper is copied into a bitmap only when it fills that bitmap as it is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/desktop.c"
#include <hostrt.h>

#define TARGET_DC    ((HDC)1)
#define SOURCE_DC    ((HDC)2)
#define OLD_BITMAP   ((HBITMAP)0x99)
#define WALLPAPER    ((HBITMAP)0x100)

SPIVALUES gspv;

static DC Dc;
static SURFACE Target, Wallpaper;
static LFONT Font;
static HBITMAP Selected;
static BOOL NoDc, NoSourceDc, NoSelect, BlitFails;
static LONG DcLocks, SurfaceLocks, SourceDcs;
static ULONG Blits;

PVOID NTAPI GDIOBJ_LockObject(HGDIOBJ Object, UCHAR Type)
{
    HOST_CHECK(Object == TARGET_DC);
    if (NoDc)
        return NULL;
    DcLocks++;
    return &Dc;
}

VOID NTAPI GDIOBJ_vUnlockObject(POBJ Object) { DcLocks--; }

PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ Object, DWORD Type)
{
    HOST_CHECK(Object == WALLPAPER);
    SurfaceLocks++;
    return (PGDIOBJ)&Wallpaper;
}

VOID NTAPI GDIOBJ_vDereferenceObject(POBJ Object) { SurfaceLocks--; }

HDC APIENTRY NtGdiCreateCompatibleDC(HDC hdc)
{
    HOST_CHECK(hdc == TARGET_DC && DcLocks == 0 && SurfaceLocks == 0);
    if (NoSourceDc)
        return NULL;
    SourceDcs++;
    return SOURCE_DC;
}

BOOL APIENTRY NtGdiDeleteObjectApp(HANDLE Object)
{
    HOST_CHECK(Object == SOURCE_DC && Selected == OLD_BITMAP);
    SourceDcs--;
    return TRUE;
}

HBITMAP APIENTRY NtGdiSelectBitmap(HDC hdc, HBITMAP hbm)
{
    HBITMAP Old = Selected;

    HOST_CHECK(hdc == SOURCE_DC);
    if (NoSelect)
        return NULL;
    Selected = hbm;
    return Old;
}

BOOL APIENTRY NtGdiBitBlt(HDC hdc, INT x, INT y, INT cx, INT cy, HDC hdcSrc, INT xSrc, INT ySrc, DWORD Rop,
                          DWORD Color, FLONG Flags)
{
    HOST_CHECK(hdc == TARGET_DC && hdcSrc == SOURCE_DC && Selected == WALLPAPER && Rop == SRCCOPY);
    HOST_CHECK(x == 0 && y == 0 && xSrc == 0 && ySrc == 0 && cx == 1024 && cy == 768);
    Blits++;
    return !BlitFails;
}

static void Init(void)
{
    NoDc = NoSourceDc = NoSelect = BlitFails = FALSE;
    Blits = 0;
    Selected = OLD_BITMAP;
    Dc.BaseObject.hHmgr = (HGDIOBJ)GDILoObjType_LO_DC_TYPE;
    Font.BaseObject.hHmgr = (HGDIOBJ)GDILoObjType_LO_FONT_TYPE;
    Dc.dclevel.plfnt = &Font;
    Dc.dctype = DCTYPE_MEMORY;
    Dc.dclevel.pSurface = &Target;
    Target.SurfObj.sizlBitmap.cx = Wallpaper.SurfObj.sizlBitmap.cx = 1024;
    Target.SurfObj.sizlBitmap.cy = Wallpaper.SurfObj.sizlBitmap.cy = 768;
    Target.SurfObj.iBitmapFormat = Wallpaper.SurfObj.iBitmapFormat = BMF_32BPP;
    gspv.hbmWallpaper = WALLPAPER;
    gspv.cxWallpaper = 1024;
    gspv.cyWallpaper = 768;
    gspv.WallpaperMode = wmFill;
    gspv.bBootScreenWallpaper = FALSE;
}

static void Check(const char *Name, BOOL Expected, ULONG ExpectedBlits)
{
    BOOL Copied = IntCopyWallpaper(TARGET_DC);

    HOST_CHECK_MSG(!Copied == !Expected, "%s: copied %d", Name, Copied);
    HOST_CHECK_MSG(Blits == ExpectedBlits, "%s: %u blits", Name, (unsigned)Blits);
    HOST_CHECK_MSG(DcLocks == 0 && SurfaceLocks == 0 && SourceDcs == 0, "%s: something is still held", Name);
    Init();
}

int main(void)
{
    static const WALLPAPER_MODE Others[] = { wmCenter, wmTile, wmStretch, wmFit };
    ULONG i;

    Init();
    Check("a wallpaper of the right size", TRUE, 1);
    gspv.WallpaperMode = wmSpan;
    Check("a spanned wallpaper of the right size", TRUE, 1);
    Wallpaper.SurfObj.iBitmapFormat = BMF_16BPP;
    Check("a 16 bpp wallpaper", TRUE, 1);

    for (i = 0; i < ARRAYSIZE(Others); i++)
    {
        gspv.WallpaperMode = Others[i];
        Check("another layout", FALSE, 0);
    }
    gspv.cxWallpaper = 1600;
    Check("a wider wallpaper", FALSE, 0);
    gspv.cyWallpaper = 600;
    Check("a lower wallpaper", FALSE, 0);
    gspv.hbmWallpaper = NULL;
    Check("no wallpaper", FALSE, 0);
    gspv.bBootScreenWallpaper = TRUE;
    Check("the boot screen", FALSE, 0);
    Wallpaper.SurfObj.iBitmapFormat = BMF_8BPP;
    Check("a wallpaper with a palette", FALSE, 0);

    Dc.dctype = DCTYPE_DIRECT;
    Check("a screen", FALSE, 0);
    Target.SurfObj.sizlBitmap.cx = 1280;
    Check("a wider bitmap", FALSE, 0);
    Dc.dclevel.pSurface = NULL;
    Check("no bitmap", FALSE, 0);
    NoDc = TRUE;
    Check("no device context", FALSE, 0);
    NoSourceDc = TRUE;
    Check("no memory", FALSE, 0);
    NoSelect = TRUE;
    Check("a busy wallpaper", FALSE, 0);
    BlitFails = TRUE;
    Check("a failed copy", FALSE, 1);
    return HOST_CHECK_DONE();
}
