/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Painting an uncovered strip of the desktop costs the strip, not the rectangle around it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/desktop.c"
#include <hostrt.h>

#define SCREEN_DC  ((HDC)1)
#define BUFFER_DC  ((HDC)2)
#define BUFFER_BM  ((HBITMAP)3)
#define OLD_BITMAP ((HBITMAP)4)
#define WIDTH      1024
#define HEIGHT     768
#define ORIGIN_X   7
#define ORIGIN_Y   5

SPIVALUES gspv;
static BOOLEAN DebuggerEnabled;
PBOOLEAN KdDebuggerEnabled = &DebuggerEnabled;
BOOL g_PaintDesktopVersion, g_AlwaysDisplayVersion;

static DC Dc;
static REGION Region;
static LFONT Font;
static RECTL Rects[64];
static THREADINFO Thread;
static DESKTOP Station;
static WND Desktop;
static CLS Class;
static UCHAR Screen[HEIGHT][WIDTH];
static UCHAR Buffer[HEIGHT][WIDTH];
static POINTL Viewport;
static SIZEL BufferSize;
static ULONG Dcs, Bitmaps, BufferPixels, BlitPixels, Blits;
static BOOL NoBitmap;

PVOID NTAPI GDIOBJ_LockObject(HGDIOBJ Object, UCHAR Type) { return &Dc; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ Object) { }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return &Desktop; }
PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return &Thread; }
LONG NTAPI UserGetSystemMetrics(ULONG Index) { return 0; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return FALSE; }
BOOL FASTCALL UserSystemParametersInfo(UINT Action, UINT Param, PVOID Data, UINT Update) { return FALSE; }
HGDIOBJ FASTCALL IntGetSysColorBrush(INT Index) { return (HGDIOBJ)6; }
HBRUSH APIENTRY NtGdiSelectBrush(HDC hdc, HBRUSH Brush) { return Brush; }

HFONT APIENTRY NtGdiSelectFont(HDC hDC, HFONT hFont) { return hFont; }
HFONT FASTCALL GreCreateFontIndirectW(const LOGFONTW *LogFont) { return NULL; }
INT FASTCALL IntGdiSetBkMode(HDC hDC, INT Mode) { return Mode; }
COLORREF FASTCALL IntGdiSetTextColor(HDC hDC, COLORREF Color) { return Color; }
UINT FASTCALL IntGdiSetTextAlign(HDC hDC, UINT Mode) { return Mode; }
BOOL FASTCALL GreGetTextExtentW(HDC hDC, PCWCH String, INT Count, PSIZE Size, UINT Flags) { return TRUE; }

BOOL APIENTRY GreExtTextOutW(HDC hDC, INT X, INT Y, UINT Options, PRECTL Rect, PCWCH String, INT Count,
                             const INT *Dx, DWORD CodePage)
{
    return TRUE;
}

BOOL FASTCALL GreGetDCOrgEx(HDC hdc, PPOINTL Origin, PRECTL Rect)
{
    Origin->x = Origin->y = 0;
    return TRUE;
}

INT FASTCALL GdiGetClipBox(HDC hdc, LPRECT Rect)
{
    if (hdc == BUFFER_DC)
    {
        RECTL_vSetRect(Rect, -Viewport.x, -Viewport.y, BufferSize.cx - Viewport.x, BufferSize.cy - Viewport.y);
        return SIMPLEREGION;
    }
    HOST_CHECK(hdc == SCREEN_DC);
    *Rect = Region.rdh.rcBound;
    RECTL_vOffsetRect(Rect, -ORIGIN_X, -ORIGIN_Y);
    return Region.rdh.nCount > 1 ? COMPLEXREGION : Region.rdh.nCount ? SIMPLEREGION : NULLREGION;
}

HDC APIENTRY NtGdiCreateCompatibleDC(HDC hdc) { HOST_CHECK(hdc == SCREEN_DC); Dcs++; return BUFFER_DC; }
BOOL FASTCALL IntGdiDeleteDC(HDC hdc, BOOL Force) { HOST_CHECK(hdc == BUFFER_DC); Dcs--; return TRUE; }

HBITMAP APIENTRY NtGdiCreateCompatibleBitmap(HDC hdc, INT cx, INT cy)
{
    HOST_CHECK(hdc == SCREEN_DC && cx > 0 && cy > 0 && cx <= WIDTH && cy <= HEIGHT);
    if (NoBitmap)
        return NULL;
    Bitmaps++;
    BufferSize.cx = cx;
    BufferSize.cy = cy;
    BufferPixels += cx * cy;
    RtlZeroMemory(Buffer, sizeof(Buffer));
    return BUFFER_BM;
}

BOOL NTAPI GreDeleteObject(HGDIOBJ Object) { HOST_CHECK(Object == BUFFER_BM); Bitmaps--; return TRUE; }
HBITMAP APIENTRY NtGdiSelectBitmap(HDC hdc, HBITMAP hbm) { HOST_CHECK(hdc == BUFFER_DC); return OLD_BITMAP; }

BOOL FASTCALL GreSetViewportOrgEx(HDC hdc, int X, int Y, LPPOINT Point)
{
    HOST_CHECK(hdc == BUFFER_DC);
    Viewport.x = X;
    Viewport.y = Y;
    return TRUE;
}

static BOOL Visible(INT x, INT y)
{
    ULONG i;

    for (i = 0; i < Region.rdh.nCount; i++)
    {
        if (x >= Rects[i].left && x < Rects[i].right && y >= Rects[i].top && y < Rects[i].bottom)
            return TRUE;
    }
    return FALSE;
}

BOOL APIENTRY NtGdiPatBlt(HDC hdc, INT x, INT y, INT cx, INT cy, DWORD Rop)
{
    INT i, j;

    for (j = y; j < y + cy; j++)
    {
        for (i = x; i < x + cx; i++)
        {
            if (hdc == BUFFER_DC)
                Buffer[j + Viewport.y][i + Viewport.x] = 1;
            else if (Visible(i + ORIGIN_X, j + ORIGIN_Y))
                Screen[j + ORIGIN_Y][i + ORIGIN_X]++;
        }
    }
    return TRUE;
}

BOOL APIENTRY NtGdiBitBlt(HDC hdc, INT x, INT y, INT cx, INT cy, HDC hdcSrc, INT xSrc, INT ySrc, DWORD Rop,
                          DWORD Color, FLONG Flags)
{
    INT i, j;

    HOST_CHECK(hdc == SCREEN_DC && hdcSrc == BUFFER_DC && x == xSrc && y == ySrc && Rop == SRCCOPY);
    Blits++;
    BlitPixels += cx * cy;
    for (j = 0; j < cy; j++)
    {
        for (i = 0; i < cx; i++)
        {
            if (Visible(x + i + ORIGIN_X, y + j + ORIGIN_Y))
                Screen[y + j + ORIGIN_Y][x + i + ORIGIN_X] += Buffer[ySrc + j + Viewport.y][xSrc + i + Viewport.x];
        }
    }
    return TRUE;
}

static ULONG Paint(const RECTL *List, ULONG Count)
{
    ULONG i, Pixels = 0, Wrong = 0;
    INT x, y;

    RtlCopyMemory(Rects, List, Count * sizeof(RECTL));
    Region.Buffer = Rects;
    Region.rdh.nCount = Count;
    Region.rdh.rcBound = List[0];
    for (i = 0; i < Count; i++)
    {
        Region.rdh.rcBound.left = min(Region.rdh.rcBound.left, List[i].left);
        Region.rdh.rcBound.top = min(Region.rdh.rcBound.top, List[i].top);
        Region.rdh.rcBound.right = max(Region.rdh.rcBound.right, List[i].right);
        Region.rdh.rcBound.bottom = max(Region.rdh.rcBound.bottom, List[i].bottom);
        Pixels += (List[i].right - List[i].left) * (List[i].bottom - List[i].top);
    }
    RtlZeroMemory(Screen, sizeof(Screen));
    BufferPixels = BlitPixels = Blits = 0;
    HOST_CHECK(IntPaintDesktop(SCREEN_DC));
    HOST_CHECK(Dcs == 0 && Bitmaps == 0);
    for (y = 0; y < HEIGHT; y++)
    {
        for (x = 0; x < WIDTH; x++)
            Wrong += Screen[y][x] != Visible(x, y);
    }
    HOST_CHECK(Wrong == 0);
    return Pixels;
}

int main(void)
{
    static const RECTL Whole[] = { { 10, 20, 1010, 680 } };
    static const RECTL DownRight[] = { { 10, 20, 1010, 23 }, { 10, 23, 14, 680 } };
    static const RECTL UpLeft[] = { { 1006, 20, 1010, 677 }, { 10, 677, 1010, 680 } };
    static const RECTL AroundIcon[] = { { 10, 20, 1010, 24 }, { 10, 24, 12, 300 }, { 10, 300, 1010, 303 }, { 10, 303, 12, 680 } };
    static const RECTL AlmostFull[] = { { 10, 20, 1010, 60 }, { 10, 60, 500, 70 }, { 510, 60, 1010, 70 }, { 10, 70, 1010, 680 } };
    RECTL Many[64];
    ULONG i, Pixels;

    g_AlwaysDisplayVersion = TRUE;
    Thread.rpdesk = &Station;
    Station.DesktopWindow = (HWND)5;
    Dc.BaseObject.hHmgr = (HGDIOBJ)GDILoObjType_LO_DC_TYPE;
    Dc.dclevel.plfnt = &Font;
    Font.BaseObject.hHmgr = (HGDIOBJ)GDILoObjType_LO_FONT_TYPE;
    Dc.dctype = DCTYPE_DIRECT;
    Dc.prgnVis = &Region;
    Dc.pdcattr = &Dc.dcattr;
    Dc.pdcattr->mxWorldToDevice.flAccel = XFORM_SCALE | XFORM_UNITY;
    Desktop.pcls = &Class;
    Class.hbrBackground = (HBRUSH)(COLOR_BACKGROUND + 1);

    Pixels = Paint(Whole, RTL_NUMBER_OF(Whole));
    HOST_CHECK(BufferPixels == Pixels && BlitPixels == Pixels && Blits == 1);

    Pixels = Paint(DownRight, RTL_NUMBER_OF(DownRight));
    HOST_CHECK(BufferPixels == Pixels && BlitPixels == Pixels);

    Pixels = Paint(UpLeft, RTL_NUMBER_OF(UpLeft));
    HOST_CHECK(BufferPixels == Pixels && BlitPixels == Pixels);

    Pixels = Paint(AroundIcon, RTL_NUMBER_OF(AroundIcon));
    HOST_CHECK(BufferPixels == Pixels && BlitPixels == Pixels);

    Paint(AlmostFull, RTL_NUMBER_OF(AlmostFull));
    HOST_CHECK(Blits == 1 && BlitPixels == 1000 * 660);

    for (i = 0; i < RTL_NUMBER_OF(Many); i++)
        RECTL_vSetRect(&Many[i], 10 + 13 * i, 20 + 10 * i, 20 + 13 * i, 30 + 10 * i);
    Paint(Many, RTL_NUMBER_OF(Many));
    HOST_CHECK(Blits == 1);

    NoBitmap = TRUE;
    Paint(DownRight, RTL_NUMBER_OF(DownRight));
    HOST_CHECK(Blits == 0);
    return HOST_CHECK_DONE();
}
