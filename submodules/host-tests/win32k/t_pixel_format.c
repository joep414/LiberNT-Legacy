/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The display driver sets the pixel format of a window it has no window object for yet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/ntgdi/wingl.c"
#include <hostrt.h>

#define WINDOW_DC   ((HDC)0x10)
#define MEMORY_DC   ((HDC)0x20)
#define WINDOW      ((HWND)0x30)

static DC Dc;
static PDEVOBJ Device;
static SURFACE Screen;
static SURFOBJ OwnSurface;
static EWNDOBJ WndObj;
static WND Window;
static LFONT Font;
static BOOL HasWndObj, CreatesWndObj;
static LONG UserLocks, DcLocks, DeviceLocks;
static ULONG Sets, Swaps, LastError;
static SURFOBJ *SetSurface, *SwapSurface;
static WNDOBJ *SwapObject;

PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ Object, UCHAR Type)
{
    if (Object != WINDOW_DC && Object != MEMORY_DC)
        return NULL;
    DcLocks++;
    return (PGDIOBJ)&Dc;
}

VOID NTAPI GDIOBJ_vUnlockObject(POBJ Object) { DcLocks--; }
VOID FASTCALL UserEnterExclusive(VOID) { HOST_CHECK(DcLocks == 0); UserLocks++; }
VOID FASTCALL UserLeave(VOID) { UserLocks--; }
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { HOST_CHECK(UserLocks != 0); DeviceLocks++; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { DeviceLocks--; }
VOID APIENTRY EngSetLastError(ULONG Error) { LastError = Error; }
VOID FASTCALL SetLastNtError(NTSTATUS Status) { LastError = Status; }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return hWnd == WINDOW ? &Window : NULL; }
VOID FASTCALL IntCompositionMarkOpenGL(PWND Wnd) { HOST_CHECK(Wnd == &Window); }
VOID FASTCALL DceReleaseCompositionDc(HDC hdc) { }
VOID NTAPI PDEVOBJ_vRelease(PPDEVOBJ ppdev) { HOST_CHECK(ppdev == &Device && DeviceLocks == 0); ppdev->cPdevRefs--; }

HWND FASTCALL UserGethWnd(HDC hdc, PWNDOBJ *pwndo)
{
    HOST_CHECK(UserLocks != 0);
    if (HasWndObj)
        *pwndo = (PWNDOBJ)&WndObj;
    return hdc == WINDOW_DC ? WINDOW : NULL;
}

static LONG APIENTRY Describe(DHPDEV dhpdev, LONG Format, ULONG Size, PIXELFORMATDESCRIPTOR *Descriptor)
{
    return 2;
}

static BOOL APIENTRY Set(SURFOBJ *Surface, LONG Format, HWND hWnd)
{
    HOST_CHECK(DcLocks == 0 && UserLocks != 0 && DeviceLocks == 1 && hWnd == WINDOW);
    Sets++;
    SetSurface = Surface;
    HasWndObj |= CreatesWndObj;
    return Format == 2;
}

static BOOL APIENTRY Swap(SURFOBJ *Surface, WNDOBJ *Object)
{
    HOST_CHECK(DcLocks == 0 && UserLocks != 0 && DeviceLocks == 1);
    Swaps++;
    SwapSurface = Surface;
    SwapObject = Object;
    return TRUE;
}

static BOOL Balanced(VOID)
{
    return UserLocks == 0 && DcLocks == 0 && DeviceLocks == 0 && Device.cPdevRefs == 1;
}

int main(void)
{
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE;
    Dc.dclevel.plfnt = &Font;
    Dc.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    Dc.ppdev = &Device;
    Device.pSurface = &Screen;
    Device.cPdevRefs = 1;
    Device.DriverFunctions.DescribePixelFormat = Describe;
    Device.DriverFunctions.SetPixelFormat = Set;
    Device.DriverFunctions.SwapBuffers = Swap;
    ((WNDOBJ *)&WndObj)->psoOwner = &OwnSurface;

    HOST_CHECK(!NtGdiSwapBuffers(WINDOW_DC) && Swaps == 0 && LastError == ERROR_INVALID_PIXEL_FORMAT && Balanced());

    CreatesWndObj = TRUE;
    HOST_CHECK(NtGdiSetPixelFormat(WINDOW_DC, 2) && Sets == 1 && SetSurface == &Screen.SurfObj && Balanced());
    HOST_CHECK(NtGdiSwapBuffers(WINDOW_DC) && SwapSurface == &OwnSurface && SwapObject == (WNDOBJ *)&WndObj && Balanced());
    HOST_CHECK(NtGdiSetPixelFormat(WINDOW_DC, 2) && Sets == 2 && SetSurface == &OwnSurface && Balanced());
    HOST_CHECK(!NtGdiSetPixelFormat(WINDOW_DC, 1) && Sets == 3 && Balanced());

    HOST_CHECK(!NtGdiSetPixelFormat(WINDOW_DC, 0) && !NtGdiSetPixelFormat(WINDOW_DC, 3) && LastError == ERROR_INVALID_PARAMETER);
    HOST_CHECK(!NtGdiSetPixelFormat(MEMORY_DC, 2) && LastError == ERROR_INVALID_WINDOW_STYLE);
    HOST_CHECK(!NtGdiSetPixelFormat(NULL, 2) && LastError == ERROR_INVALID_HANDLE);
    Device.pSurface = NULL;
    HasWndObj = FALSE;
    HOST_CHECK(!NtGdiSetPixelFormat(WINDOW_DC, 2) && Sets == 3 && Balanced());
    return HOST_CHECK_DONE();
}
