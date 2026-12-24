/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     When the image beneath a CS_SAVEBITS window is kept, put back and dropped
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/ntgdi/region.c"
#include "subsystems/win/win32k/user/ntuser/savebits.c"
#include <hostrt.h>

#define SCREEN_DC ((HDC)0x10)
#define MEMORY_DC ((HDC)0x11)
#define IMAGE     ((HBITMAP)0x20)
#define NO_IMAGE  ((HBITMAP)0x21)

PMDEVOBJ gpmdev;
LIST_ENTRY LEDce = { &LEDce, &LEDce };

static MDEVOBJ Mdev;
static PDEVOBJ Pdev;
static SURFACE Primary, Image;
static PALETTE Palette;
static CLS Class;
static WND Desktop, Popup, Below;
static PROCESSINFO Process;
static BOOL DriverBitmap, BlitFails, Composed;
static LONG Allocations, Images, ScreenDcs;
static ULONG Restores;
static PREGION ScreenClip;

BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
BOOL FASTCALL IntIsWindowVisible(PWND Window) { return !!(Window->style & WS_VISIBLE); }
BOOL FASTCALL IntIsChildWindow(PWND Parent, PWND Child) { return FALSE; }
BOOL IntCompositionIsEnabled(VOID) { return Composed; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return &Process; }
VOID APIENTRY EngSetLastError(ULONG Error) { }

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag) { Allocations++; return calloc(1, Size); }
VOID NTAPI ExFreePoolWithTag(PVOID Pool, ULONG Tag) { Allocations--; free(Pool); }

POBJ NTAPI GDIOBJ_AllocateObject(UCHAR Type, ULONG Size, FLONG Flags)
{
    Allocations++;
    return calloc(1, Size);
}
VOID NTAPI GDIOBJ_vDeleteObject(POBJ Object) { REGION_vCleanup(Object); Allocations--; free(Object); }
VOID NTAPI GDIOBJ_vFreeObject(POBJ Object) { Allocations--; free(Object); }
HGDIOBJ NTAPI GDIOBJ_hInsertObject(POBJ Object, ULONG Owner) { return Object->hHmgr = (HGDIOBJ)Object; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ Object) { }
PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ Object, UCHAR Type) { return Object; }
PGDIOBJ NTAPI GDIOBJ_LockObjectAnyOwner(HGDIOBJ Object, UCHAR Type) { return Object; }
ULONG NTAPI GreGetObjectOwner(HGDIOBJ Object) { return GDI_OBJ_HMGR_PUBLIC; }
BOOL NTAPI GreSetObjectOwner(HGDIOBJ Object, ULONG Owner) { return TRUE; }
VOID NTAPI GDIOBJ_vSetObjectAttr(POBJ Object, PVOID Attribute) { }
PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ Object, DWORD Type) { return (PGDIOBJ)&Image; }
VOID NTAPI GDIOBJ_vDereferenceObject(POBJ Object) { }
BOOLEAN DEVBMP_bIsDriverBitmap(PSURFACE psurf) { return DriverBitmap; }
PVOID NTAPI GdiPoolAllocate(PGDI_POOL Pool) { static RGN_ATTR Attribute; return &Attribute; }
VOID NTAPI GdiPoolFree(PGDI_POOL Pool, PVOID Object) { }

BOOL NTAPI GreDeleteObject(HGDIOBJ Object)
{
    if (Object == IMAGE)
        Images--;
    else
        GDIOBJ_vDeleteObject(Object);
    return TRUE;
}

HDC FASTCALL UserGetDCEx(PWND Window, HANDLE Clip, ULONG Flags)
{
    HOST_CHECK(Window == NULL && (Flags & DCX_INTERSECTRGN) && (Flags & DCX_KEEPCLIPRGN));
    ScreenClip = Clip;
    ScreenDcs++;
    return SCREEN_DC;
}
INT FASTCALL UserReleaseDC(PWND Window, HDC hdc, BOOL EndPaint) { ScreenDcs--; return 1; }
INT FASTCALL GdiGetClipBox(HDC hdc, PRECTL Rect) { return REGION_GetRgnBox(ScreenClip, Rect); }
HDC APIENTRY NtGdiCreateCompatibleDC(HDC hdc) { return MEMORY_DC; }
BOOL FASTCALL IntGdiDeleteDC(HDC hdc, BOOL Force) { return TRUE; }
HBITMAP APIENTRY NtGdiSelectBitmap(HDC hdc, HBITMAP hbm) { return NO_IMAGE; }
HBITMAP APIENTRY NtGdiCreateCompatibleBitmap(HDC hdc, INT cx, INT cy) { Images++; return IMAGE; }
VOID FASTCALL GreLockDisplayArea(PMDEVOBJ pmdev, PRECTL Rect) { }
VOID FASTCALL GreUnlockDisplayArea(PMDEVOBJ pmdev, PRECTL Rect) { }

BOOL APIENTRY NtGdiBitBlt(HDC hdc, INT x, INT y, INT cx, INT cy, HDC hdcSrc, INT xSrc, INT ySrc, DWORD Rop,
                          DWORD Color, FLONG Flags)
{
    if (BlitFails)
        return FALSE;
    Restores += hdc == SCREEN_DC;
    return TRUE;
}

PREGION FASTCALL VIS_ComputeVisibleRegion(PWND Window, BOOLEAN Client, BOOLEAN ClipChildren, BOOLEAN ClipSiblings)
{
    return IntSysCreateRectpRgnIndirect(&Window->rcWindow);
}

static void Show(LONG cx, LONG cy)
{
    Popup.rcWindow = (RECTL){100, 100, 100 + cx, 100 + cy};
    Popup.style |= WS_VISIBLE;
    IntSaveBitsOnShow(&Popup);
}

/* Returns the area that the windows beneath have to paint */
static LONG Hide(void)
{
    PREGION Exposed = IntSysCreateRectpRgn(0, 0, Popup.rcWindow.right - 100, Popup.rcWindow.bottom - 100);
    LONG Area = 0;
    ULONG i;

    Popup.style &= ~WS_VISIBLE;
    Restores = 0;
    IntSaveBitsOnHide(&Popup, Exposed);
    for (i = 0; i < Exposed->rdh.nCount; i++)
        Area += (Exposed->Buffer[i].right - Exposed->Buffer[i].left) * (Exposed->Buffer[i].bottom - Exposed->Buffer[i].top);
    REGION_Delete(Exposed);
    HOST_CHECK(IsListEmpty(&g_SaveBits));
    HOST_CHECK(Images == 0);
    HOST_CHECK(ScreenDcs == 0);
    HOST_CHECK_MSG(Allocations == 0, "%d allocations are left", (int)Allocations);
    return Area;
}

int main(void)
{
    DCE Dce = {0};

    gpmdev = &Mdev;
    Mdev.ppdevGlobal = &Pdev;
    Pdev.pSurface = &Primary;
    *(PPALETTE *)&Primary.ppal = &Palette;
    Primary.SurfObj.sizlBitmap = (SIZEL){1000, 800};
    Desktop.style = Below.style = WS_VISIBLE;
    Desktop.spwndChild = &Popup;
    Desktop.rcWindow = Desktop.rcClient = (RECTL){0, 0, 1000, 800};
    Popup.spwndParent = Below.spwndParent = &Desktop;
    Popup.spwndNext = &Below;
    Below.spwndPrev = &Popup;
    Below.rcWindow = Below.rcClient = (RECTL){0, 0, 150, 1000};
    Popup.pcls = Below.pcls = &Class;
    Desktop.fnid = FNID_DESKTOP;

    Show(100, 100);
    HOST_CHECK(Images == 0);
    HOST_CHECK(Hide() == 100 * 100 && Restores == 0);

    Class.style = CS_SAVEBITS;
    Show(100, 100);
    HOST_CHECK(Images == 1);
    HOST_CHECK(Hide() == 0 && Restores == 1);

    /* More than half of the screen is kept only in the memory of the driver */
    Show(700, 600);
    HOST_CHECK(Images == 0);
    HOST_CHECK(Hide() == 700 * 600);
    DriverBitmap = TRUE;
    Show(700, 600);
    HOST_CHECK(Images == 1);
    HOST_CHECK(Hide() == 0 && Restores == 1);
    DriverBitmap = FALSE;

    BlitFails = TRUE;
    Show(100, 100);
    HOST_CHECK(Images == 0);
    HOST_CHECK(Hide() == 100 * 100);
    BlitFails = FALSE;
    Show(100, 100);
    BlitFails = TRUE;
    HOST_CHECK(Hide() == 100 * 100);
    BlitFails = FALSE;

    Show(100, 100);
    Palette.ulTime++;
    HOST_CHECK(Hide() == 100 * 100 && Restores == 0);
    Show(100, 100);
    Composed = TRUE;
    HOST_CHECK(Hide() == 100 * 100 && Restores == 0);
    Composed = FALSE;

    Show(100, 100);
    IntSaveBitsDiscardAll();
    HOST_CHECK(Hide() == 100 * 100 && Restores == 0);

    /* The window beneath covers the left half of the popup */
    Show(100, 100);
    Dce.DCXFlags = DCX_WINDOW | DCX_DCEBUSY;
    IntSaveBitsOnGetDC(&Dce, &Below);
    HOST_CHECK(Hide() == 50 * 100 && Restores == 1);
    Show(100, 100);
    IntSaveBitsOnWindowChange(&Below);
    HOST_CHECK(Hide() == 50 * 100 && Restores == 1);
    Show(100, 100);
    IntSaveBitsOnGetDC(&Dce, &Desktop);
    HOST_CHECK(Hide() == 100 * 100 && Restores == 0);
    return HOST_CHECK_DONE();
}
