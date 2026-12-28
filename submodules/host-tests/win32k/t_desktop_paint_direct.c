/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A desktop of one layer is painted without a bitmap in between
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/desktop.c"
#include <hostrt.h>

#define TARGET ((HDC)(ULONG_PTR)(GDILoObjType_LO_DC_TYPE | 1))
#define BUFFER ((HDC)(ULONG_PTR)(GDILoObjType_LO_DC_TYPE | 2))
#define PICTURE ((HBITMAP)0x77)

SPIVALUES gspv;
HGDIOBJ StockObjects[NB_STOCK_OBJECTS];
BOOL g_PaintDesktopVersion, g_AlwaysDisplayVersion;
ATOM AtomDwmWallpaperDim;
static BOOLEAN DebuggerEnabled;
PBOOLEAN KdDebuggerEnabled = &DebuggerEnabled;
static CLS Class;
static WND DesktopWindow;
static LFONT Font;
static DC_ATTR Attributes;
static DC TargetDc, BufferDc;
static REGION Region;
static RECTL Rects[2];
static const RECTL Screen = { 0, 0, 1024, 768 };
static ULONG Buffers, Fills, Pictures, Fonts;
static LONG CleanBoot;
static HANDLE DimProperty;
static THREADINFO Thread;
static DESKTOP Station;

PVOID NTAPI GDIOBJ_LockObject(HGDIOBJ Object, UCHAR Type) { return Object == TARGET ? &TargetDc : &BufferDc; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ Object) { }
PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return &Thread; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return &DesktopWindow; }
HANDLE FASTCALL UserGetProp(PWND Window, ATOM Atom, BOOLEAN System) { return DimProperty; }
LONG NTAPI UserGetSystemMetrics(ULONG Index) { return CleanBoot; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return FALSE; }
HBRUSH APIENTRY NtGdiSelectBrush(HDC hDC, HBRUSH Brush) { return Brush; }
HBITMAP APIENTRY NtGdiSelectBitmap(HDC hDC, HBITMAP Bitmap) { return Bitmap; }
HFONT APIENTRY NtGdiSelectFont(HDC hDC, HFONT hFont) { return hFont; }
HFONT FASTCALL GreCreateFontIndirectW(const LOGFONTW *LogFont) { Fonts++; return NULL; }
BOOL NTAPI GreDeleteObject(HGDIOBJ Object) { return TRUE; }
BOOL APIENTRY NtGdiDeleteObjectApp(HANDLE Object) { return TRUE; }
BOOL FASTCALL IntGdiDeleteDC(HDC hDC, BOOL Force) { return TRUE; }
HDC APIENTRY NtGdiCreateCompatibleDC(HDC hDC) { return BUFFER; }
int FASTCALL GreSetStretchBltMode(HDC hdc, int Mode) { return Mode; }
INT NTAPI EngMulDiv(INT a, INT b, INT c) { return (INT)((LONGLONG)a * b / c); }
BOOL FASTCALL GreSetViewportOrgEx(HDC hDC, INT X, INT Y, LPPOINT Point) { return TRUE; }
INT FASTCALL IntGdiSetBkMode(HDC hDC, INT Mode) { return Mode; }
COLORREF FASTCALL IntGdiSetTextColor(HDC hDC, COLORREF Color) { return Color; }
UINT FASTCALL IntGdiSetTextAlign(HDC hDC, UINT Mode) { return Mode; }

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context,
                                      PVOID Environment)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

BOOL APIENTRY GreExtTextOutW(HDC hDC, INT X, INT Y, UINT Options, PRECTL Rect, PCWCH String, INT Count,
                             const INT *Dx, DWORD CodePage)
{
    HOST_CHECK(hDC == BUFFER);
    return TRUE;
}

BOOL FASTCALL GreGetTextExtentW(HDC hDC, PCWCH String, INT Count, PSIZE Size, UINT Flags)
{
    Size->cx = Count * 8;
    Size->cy = 16;
    return TRUE;
}

BOOL FASTCALL UserSystemParametersInfo(UINT Action, UINT Param, PVOID Data, UINT Update)
{
    *(PRECTL)Data = Screen;
    return TRUE;
}

UINT FASTCALL UserGetMonitorRects(RECTL *Monitors, UINT Count)
{
    Monitors[0] = Screen;
    return 1;
}

BOOL NTAPI GreGetDCOrgEx(HDC hDC, PPOINTL Origin, PRECTL Window)
{
    Origin->x = Origin->y = 0;
    return TRUE;
}

INT FASTCALL GdiGetClipBox(HDC hDC, PRECTL Rect)
{
    *Rect = Region.rdh.rcBound;
    return Region.rdh.nCount > 1 ? COMPLEXREGION : SIMPLEREGION;
}

HBITMAP NTAPI GreCreateBitmap(ULONG Width, ULONG Height, ULONG Planes, ULONG Bits, PVOID Data) { return (HBITMAP)2; }

HBITMAP APIENTRY NtGdiCreateCompatibleBitmap(HDC hDC, INT Width, INT Height)
{
    Buffers++;
    return (HBITMAP)1;
}

BOOL APIENTRY NtGdiPatBlt(HDC hDC, INT X, INT Y, INT Width, INT Height, DWORD Rop)
{
    Fills += hDC == TARGET;
    return TRUE;
}

BOOL APIENTRY NtGdiBitBlt(HDC hDC, INT X, INT Y, INT Width, INT Height, HDC Source, INT SourceX, INT SourceY, DWORD Rop,
                          DWORD Color, FLONG Flags)
{
    Pictures += hDC == TARGET && !Buffers;
    return TRUE;
}

BOOL APIENTRY NtGdiStretchBlt(HDC hDC, INT X, INT Y, INT Width, INT Height, HDC Source, INT SourceX, INT SourceY,
                              INT SourceWidth, INT SourceHeight, DWORD Rop, DWORD Color)
{
    Pictures += hDC == TARGET;
    return TRUE;
}

BOOL APIENTRY NtGdiAlphaBlend(HDC hDC, LONG X, LONG Y, LONG Width, LONG Height, HDC Source, LONG SourceX, LONG SourceY,
                              LONG SourceWidth, LONG SourceHeight, BLENDFUNCTION Blend, HANDLE Transform)
{
    return TRUE;
}

BOOL FASTCALL RECTL_bIntersectRect(RECTL *Dest, const RECTL *First, const RECTL *Second)
{
    Dest->left = max(First->left, Second->left);
    Dest->top = max(First->top, Second->top);
    Dest->right = min(First->right, Second->right);
    Dest->bottom = min(First->bottom, Second->bottom);
    return Dest->left < Dest->right && Dest->top < Dest->bottom;
}

static void Paint(LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    RECTL_vSetRect(&Rects[0], Left, Top, Right, Top + 4);
    RECTL_vSetRect(&Rects[1], Left, Top + 4, Left + 4, Bottom);
    RECTL_vSetRect(&Region.rdh.rcBound, Left, Top, Right, Bottom);
    Region.Buffer = Rects;
    Region.rdh.nCount = 2;
    Buffers = Fills = Pictures = Fonts = 0;
    HOST_CHECK(IntPaintDesktop(TARGET));
}

#define DIRECT_PICTURE() HOST_CHECK(Buffers == 0 && Pictures == 1 && Fills == 0)
#define BUFFERED()       HOST_CHECK(Buffers == 2 && Pictures == 0 && Fills == 0)

int main(void)
{
    static const WALLPAPER_MODE Covering[] = { wmFill, wmStretch, wmSpan, wmTile };
    ULONG i;

    Thread.rpdesk = &Station;
    DesktopWindow.pcls = &Class;
    DesktopWindow.rcWindow = Screen;
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)(GDILoObjType_LO_FONT_TYPE | 3);
    TargetDc.BaseObject.hHmgr = TARGET;
    BufferDc.BaseObject.hHmgr = BUFFER;
    TargetDc.dclevel.plfnt = BufferDc.dclevel.plfnt = &Font;
    TargetDc.pdcattr = BufferDc.pdcattr = &Attributes;
    TargetDc.dctype = DCTYPE_DIRECT;
    DC_pmxWorldToDevice(&TargetDc)->flAccel = XFORM_SCALE | XFORM_UNITY;
    TargetDc.prgnVis = &Region;

    Paint(100, 100, 500, 400);
    HOST_CHECK(Buffers == 0 && Fills == 1);

    gspv.hbmWallpaper = PICTURE;
    gspv.cxWallpaper = 1024;
    gspv.cyWallpaper = 768;
    for (i = 0; i < RTL_NUMBER_OF(Covering); i++)
    {
        gspv.WallpaperMode = Covering[i];
        Paint(100, 100, 500, 400);
        DIRECT_PICTURE();
    }

    gspv.cxWallpaper = 640;
    gspv.cyWallpaper = 200;
    gspv.WallpaperMode = wmCenter;
    Paint(100, 100, 500, 400);
    BUFFERED();
    gspv.WallpaperMode = wmFit;
    Paint(100, 100, 500, 400);
    BUFFERED();
    gspv.WallpaperMode = wmFill;

    AtomDwmWallpaperDim = 9;
    Paint(100, 100, 500, 400);
    DIRECT_PICTURE();
    DimProperty = (HANDLE)1;
    gWallpaperDimValid = TRUE;
    gWallpaperDimMilli = 200;
    Paint(100, 100, 500, 400);
    BUFFERED();
    DimProperty = NULL;

    g_AlwaysDisplayVersion = TRUE;
    Paint(100, 100, 500, 400);
    BUFFERED();
    gDesktopText.Area = Screen;
    gDesktopText.Left = 800;
    gDesktopText.Top = 700;
    Paint(100, 100, 500, 400);
    DIRECT_PICTURE();
    Paint(700, 500, 1000, 760);
    DIRECT_PICTURE();
    HOST_CHECK(Fonts == 0);
    Paint(700, 710, 1000, 760);
    BUFFERED();
    g_AlwaysDisplayVersion = FALSE;
    Paint(700, 710, 1000, 760);
    DIRECT_PICTURE();
    g_PaintDesktopVersion = TRUE;
    Paint(700, 710, 1000, 760);
    BUFFERED();
    g_PaintDesktopVersion = FALSE;

    CleanBoot = 1;
    Paint(100, 100, 500, 400);
    BUFFERED();
    CleanBoot = 0;

    TargetDc.dctype = DCTYPE_MEMORY;
    Paint(100, 100, 500, 400);
    DIRECT_PICTURE();
    return HOST_CHECK_DONE();
}
