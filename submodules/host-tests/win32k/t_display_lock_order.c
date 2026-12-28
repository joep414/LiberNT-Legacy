/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display mode changes take the device locks of live displays before the PDEV list lock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/pdevobj.c"
#include <hostrt.h>

typedef struct _TEST_LOCK
{
    LONG Held;
    BOOLEAN Fresh;
} TEST_LOCK, *PTEST_LOCK;

static PTEST_LOCK Held[64];
static ULONG cHeld, Inversions, OutOfOrder, BadReleases, Serial, cDisabledDhpdev;
static BOOLEAN FailMeta;
static ULONG Level;
static DHPDEV DisabledDhpdev[64];
static LDEVOBJ DisplayDriver, XddmDriver, MetaDriver;
static GDI_HANDLE_TABLE Table;
static SURFACE Surfaces[64];
PGDI_HANDLE_TABLE GdiHandleTable = &Table;
PMDEVOBJ gpmdev;
HSURF gahsurfHatch[HS_DDI_MAX];
DRVFN gPanDispDrvFn[1];
ULONG gPanDispDrvCount;

static BOOLEAN IsDevLock(PTEST_LOCK Lock, PPDEVOBJ *pppdev)
{
    PPDEVOBJ ppdev;

    for (ppdev = gppdevList; ppdev != NULL; ppdev = ppdev->ppdevNext)
    {
        if ((PTEST_LOCK)ppdev->hsemDevLock == Lock)
        {
            *pppdev = ppdev;
            return TRUE;
        }
    }
    return FALSE;
}

HSEMAPHORE APIENTRY EngCreateSemaphore(VOID)
{
    PTEST_LOCK Lock = calloc(1, sizeof(*Lock));

    Lock->Fresh = ghsemPDEV != NULL && ((PTEST_LOCK)ghsemPDEV)->Held != 0;
    return (HSEMAPHORE)Lock;
}

VOID SOLID_vForgetAll(VOID)
{
}

VOID APIENTRY EngDeleteSemaphore(HSEMAPHORE hsem)
{
    PTEST_LOCK Lock = (PTEST_LOCK)hsem;

    HOST_CHECK(Lock->Held == 0);
    free(Lock);
}

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE hsem)
{
    PTEST_LOCK Lock = (PTEST_LOCK)hsem;
    PPDEVOBJ ppdev, ppdevOther;
    ULONG i;

    if (Lock->Held == 0 && !Lock->Fresh && IsDevLock(Lock, &ppdev))
    {
        if (((PTEST_LOCK)ghsemPDEV)->Held != 0)
            Inversions++;
        for (i = 0; i < cHeld; i++)
        {
            if (Held[i] != Lock && IsDevLock(Held[i], &ppdevOther) && !Held[i]->Fresh &&
                ppdevOther != gpmdev->ppdevGlobal && ppdev != gpmdev->ppdevGlobal &&
                (ULONG_PTR)Held[i] < (ULONG_PTR)Lock)
            {
                OutOfOrder++;
            }
        }
    }
    Lock->Held++;
    HOST_CHECK(cHeld < RTL_NUMBER_OF(Held));
    Held[cHeld++] = Lock;
}

VOID APIENTRY EngAcquireSemaphoreShared(HSEMAPHORE hsem)
{
    EngAcquireSemaphore(hsem);
}

VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE hsem)
{
    PTEST_LOCK Lock = (PTEST_LOCK)hsem;

    if (cHeld == 0 || Held[--cHeld] != Lock)
        BadReleases++;
    Lock->Held--;
}

BOOL APIENTRY EngIsSemaphoreOwnedByCurrentThread(HSEMAPHORE hsem)
{
    return ((PTEST_LOCK)hsem)->Held != 0;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
UINT FASTCALL UserGetSystemDpi(VOID) { return USER_SYSTEM_DPI_DEFAULT; }
ULONG EngpGetDisplayDriverAccelerationLevel(PGRAPHICS_DEVICE pGraphicsDevice) { return 0; }
PPDEVOBJ MultiScreenDevice(PPDEVOBJ ppdev) { return ppdev; }
VOID NTAPI MultiDetachDisplays(DHPDEV dhpdev) { }
VOID NTAPI MDEVOBJ_vDestroy(PMDEVOBJ pmdev) { ExFreePoolWithTag(pmdev, GDITAG_MDEV); }
BOOL LDEVOBJ_bCaptureScreenMode(PGRAPHICS_DEVICE pGraphicsDevice, const DEVMODEW *pdm, PDEVMODEW *ppdm) { return FALSE; }
VOID NTAPI GDIOBJ_vDereferenceObject(POBJ pobj) { }
VOID NTAPI GDIOBJ_vReferenceObjectByPointer(POBJ pobj) { }
VOID NTAPI EngpReleasePointer(PPDEVOBJ ppdev) { }
VOID APIENTRY EngUnloadImage(HANDLE hModule) { }
VOID SURFACE_vMoveRedirection(PPDEVOBJ ppdevFrom, PPDEVOBJ ppdevTo) { HOST_CHECK(ppdevFrom != NULL && ppdevFrom != ppdevTo); }
ULONG DEVBMP_cConvertAllToDib(PPDEVOBJ ppdev) { return 0; }
VOID DDRAW_vAttachDevice(PPDEVOBJ ppdev) { }
VOID DDRAW_vDetachDevice(PPDEVOBJ ppdev) { }
VOID DDRAW_vLoseSurfaces(PPDEVOBJ ppdev) { HOST_CHECK(EngIsSemaphoreOwnedByCurrentThread(ppdev->hsemDevLock)); }
VOID DDRAW_vExchangeDevices(PPDEVOBJ ppdev, PPDEVOBJ ppdev2) { }

PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ hobj, DWORD uchType)
{
    if (hobj == NULL)
        return NULL;
    HOST_CHECK(uchType == GDI_OBJECT_TYPE_BITMAP);
    return &Surfaces[(ULONG_PTR)hobj - 1];
}

PLDEVOBJ NTAPI LDEVOBJ_pLoadDriver(PWSTR pwszDriverName, ULONG ldevtype)
{
    return wcscmp(pwszDriverName, L"xddm") == 0 ? &XddmDriver : &DisplayDriver;
}

PLDEVOBJ LDEVOBJ_pLoadInternal(PFN_DrvEnableDriver pfnEnableDriver, ULONG ldevtype)
{
    return FailMeta ? NULL : &MetaDriver;
}

static DHPDEV APIENTRY TestEnablePDEV(DEVMODEW *pdm, LPWSTR pwszLogAddress, ULONG cPat, HSURF *phsurfPatterns, ULONG cjCaps,
                                      ULONG *pdevcaps, ULONG cjDevInfo, DEVINFO *pdi, HDEV hdev, LPWSTR pwszDeviceName, HANDLE hDriver)
{
    Level = ((PPDEVOBJ)hdev)->dwAccelerationLevel;
    return (DHPDEV)(ULONG_PTR)++Serial;
}

static VOID APIENTRY TestCompletePDEV(DHPDEV dhpdev, HDEV hdev) { }

static HSURF APIENTRY TestEnableSurface(DHPDEV dhpdev)
{
    HOST_CHECK((ULONG_PTR)dhpdev <= RTL_NUMBER_OF(Surfaces));
    return (HSURF)dhpdev;
}

static VOID APIENTRY TestDisableSurface(DHPDEV dhpdev) { }

static VOID APIENTRY TestDisablePDEV(DHPDEV dhpdev)
{
    HOST_CHECK(cDisabledDhpdev < RTL_NUMBER_OF(DisabledDhpdev));
    DisabledDhpdev[cDisabledDhpdev++] = dhpdev;
}

static BOOL APIENTRY TestAssertMode(DHPDEV dhpdev, BOOL bEnable) { return TRUE; }

static HBITMAP APIENTRY TestCreateDeviceBitmap(DHPDEV dhpdev, SIZEL sizl, ULONG iFormat) { return NULL; }

static BOOLEAN WasDisabled(DHPDEV dhpdev)
{
    ULONG i;

    for (i = 0; i < cDisabledDhpdev; i++)
    {
        if (DisabledDhpdev[i] == dhpdev)
            return TRUE;
    }
    return FALSE;
}

static VOID InitDriver(PLDEVOBJ pldev, ULONG ldevtype, BOOLEAN Xddm)
{
    RtlZeroMemory(pldev, sizeof(*pldev));
    pldev->ldevtype = ldevtype;
    pldev->pfn.EnablePDEV = TestEnablePDEV;
    pldev->pfn.CompletePDEV = TestCompletePDEV;
    pldev->pfn.EnableSurface = TestEnableSurface;
    pldev->pfn.DisableSurface = TestDisableSurface;
    pldev->pfn.DisablePDEV = TestDisablePDEV;
    pldev->pfn.AssertMode = TestAssertMode;
    if (Xddm)
        pldev->pfn.CreateDeviceBitmap = TestCreateDeviceBitmap;
}

static VOID InitMode(PDEVMODEW pdm, BOOLEAN Xddm, ULONG Width)
{
    RtlZeroMemory(pdm, sizeof(*pdm));
    pdm->dmSize = sizeof(*pdm);
    pdm->dmPelsWidth = Width;
    pdm->dmPelsHeight = 480;
    wcscpy(pdm->dmDeviceName, Xddm ? L"xddm" : L"wddm");
}

static VOID CheckOrder(const char *Case)
{
    HOST_CHECK_MSG(Inversions == 0, "%s: %u device locks taken while the PDEV list was owned", Case, Inversions);
    HOST_CHECK_MSG(OutOfOrder == 0, "%s: %u display device locks taken out of blit order", Case, OutOfOrder);
    HOST_CHECK_MSG(BadReleases == 0, "%s: %u locks released out of order", Case, BadReleases);
    HOST_CHECK_MSG(cHeld == 0, "%s: %u locks left held", Case, cHeld);
    Inversions = OutOfOrder = BadReleases = cHeld = 0;
}

static VOID Single(BOOLEAN Xddm)
{
    GRAPHICS_DEVICE Screen = { 0 }, Other = { 0 };
    DEVMODEW Mode, NewMode, OtherMode;
    UCHAR Buffer[sizeof(MDEVOBJ) + sizeof(MDEVDISPLAY)] = { 0 };
    PMDEVOBJ pmdev = (PMDEVOBJ)Buffer;
    PPDEVOBJ ppdev;
    DHPDEV dhpdevOld, dhpdevOther;

    InitMode(&Mode, Xddm, 640);
    Screen.StateFlags = DISPLAY_DEVICE_PRIMARY_DEVICE;
    ppdev = PDEVOBJ_Create(&Screen, &Mode, 3, LDEV_DEVICE_DISPLAY);
    HOST_CHECK(ppdev != NULL);
    pmdev->cDev = 1;
    pmdev->ppdevGlobal = pmdev->dev[0].ppdev = ppdev;
    gpmdev = pmdev;
    CheckOrder("creating the only display");

    dhpdevOld = ppdev->dhpdev;
    InitMode(&NewMode, Xddm, 800);
    Level = 0;
    HOST_CHECK(PDEVOBJ_bSwitchMode(ppdev, &NewMode));
    HOST_CHECK(ppdev->pdmwDev->dmPelsWidth == 800);
    HOST_CHECK(!(ppdev->flFlags & PDEV_DISABLED));
    HOST_CHECK(Level == 3 && ppdev->dwAccelerationLevel == 3);
    HOST_CHECK(WasDisabled(dhpdevOld));
    CheckOrder("a mode change of the only display");

    InitMode(&OtherMode, Xddm, 1024);
    HOST_CHECK(PDEVOBJ_bParkDetachedDisplay(&Other, &OtherMode));
    dhpdevOther = gppdevDetached->dhpdev;
    dhpdevOld = ppdev->dhpdev;
    HOST_CHECK(PDEVOBJ_bReturnToDetachedDisplay(ppdev));
    HOST_CHECK(gppdevDetached == NULL);
    HOST_CHECK(ppdev->dhpdev == dhpdevOther && ppdev->pGraphicsDevice == &Other);
    HOST_CHECK(Other.StateFlags == (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE));
    HOST_CHECK(!(Screen.StateFlags & (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE)));
    HOST_CHECK(WasDisabled(dhpdevOld));
    CheckOrder("the return to the detached display");
    HOST_CHECK(!PDEVOBJ_bReturnToDetachedDisplay(ppdev));
    CheckOrder("the return without a detached display");

    PDEVOBJ_vRelease(ppdev);
    HOST_CHECK(gppdevList == NULL);
    gpmdev = NULL;
}

static VOID Multi(BOOLEAN Xddm)
{
    GRAPHICS_DEVICE Screens[2] = { { 0 }, { 0 } };
    DEVMODEW Modes[2], NewModes[2], Again;
    PDEVMODEW apdm[2];
    PPDEVOBJ appdev[2], ppdevGlobal, ppdevRemaining, ppdevLow, ppdevHigh;
    PMDEVOBJ pmdev;
    DHPDEV dhpdev;
    ULONG i;
    LONG Allocations;

    for (i = 0; i < 2; i++)
    {
        InitMode(&Modes[i], Xddm, 640);
        Modes[i].dmPosition.x = i * 640;
        Modes[i].dmFields = DM_POSITION;
        appdev[i] = PDEVOBJ_Create(&Screens[i], &Modes[i], 3, LDEV_DEVICE_DISPLAY);
        HOST_CHECK(appdev[i] != NULL);
    }
    pmdev = ExAllocatePoolZero(PagedPool, sizeof(MDEVOBJ) + 2 * sizeof(MDEVDISPLAY), GDITAG_MDEV);
    pmdev->cDev = 2;
    pmdev->dev[0].ppdev = appdev[0];
    pmdev->dev[1].ppdev = appdev[1];
    ppdevGlobal = PDEVOBJ_Create(NULL, (PDEVMODEW)pmdev, 0, LDEV_DEVICE_META);
    HOST_CHECK(ppdevGlobal != NULL && PDEVOBJ_pSurface(ppdevGlobal) != NULL);
    pmdev->ppdevGlobal = ppdevGlobal;
    gpmdev = pmdev;
    CheckOrder("creating several displays");

    Allocations = HostPoolAllocations - HostPoolFrees;
    dhpdev = ppdevGlobal->dhpdev;
    InitMode(&NewModes[1], Xddm, 800);
    apdm[0] = &NewModes[1];
    HOST_CHECK(PDEVOBJ_bSwitchMultiDisplayMode(pmdev, 1, &appdev[1], apdm));
    HOST_CHECK(appdev[1]->pdmwDev->dmPelsWidth == 800);
    HOST_CHECK(ppdevGlobal->dhpdev != dhpdev);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Allocations);
    CheckOrder("a mode change of one of several displays");

    ppdevLow = (ULONG_PTR)appdev[0]->hsemDevLock < (ULONG_PTR)appdev[1]->hsemDevLock ? appdev[0] : appdev[1];
    ppdevHigh = ppdevLow == appdev[0] ? appdev[1] : appdev[0];
    InitMode(&NewModes[0], Xddm, 1024);
    InitMode(&NewModes[1], Xddm, 1280);
    {
        PPDEVOBJ appdevBoth[2] = { ppdevLow, ppdevHigh };
        PDEVMODEW apdmBoth[2] = { &NewModes[0], &NewModes[1] };

        dhpdev = ppdevGlobal->dhpdev;
        HOST_CHECK(PDEVOBJ_bSwitchMultiDisplayMode(pmdev, 2, appdevBoth, apdmBoth));
        HOST_CHECK(ppdevLow->pdmwDev->dmPelsWidth == 1024 && ppdevHigh->pdmwDev->dmPelsWidth == 1280);
        HOST_CHECK(ppdevGlobal->dhpdev != dhpdev);
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Allocations);
        CheckOrder("a mode change of several displays at once");

        FailMeta = TRUE;
        InitMode(&Again, Xddm, 1600);
        apdmBoth[0] = &Again;
        HOST_CHECK(!PDEVOBJ_bSwitchMultiDisplayMode(pmdev, 2, appdevBoth, apdmBoth));
        HOST_CHECK(ppdevLow->pdmwDev->dmPelsWidth == 1024 && ppdevHigh->pdmwDev->dmPelsWidth == 1280);
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Allocations);
        CheckOrder("a failed mode change of several displays");
        FailMeta = FALSE;
    }

    HOST_CHECK(PDEVOBJ_bDetachDisplay(&pmdev, appdev[1], &ppdevRemaining));
    gpmdev = pmdev;
    HOST_CHECK(pmdev->cDev == 1 && pmdev->ppdevGlobal == ppdevGlobal);
    HOST_CHECK(ppdevGlobal->pGraphicsDevice == &Screens[0]);
    HOST_CHECK(!(Screens[1].StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP));
    CheckOrder("a display leaving the desktop");

    PDEVOBJ_vRelease(appdev[1]);
    PDEVOBJ_vRelease(ppdevGlobal);
    PDEVOBJ_vRelease(ppdevGlobal);
    MDEVOBJ_vDestroy(pmdev);
    gpmdev = NULL;
    CheckOrder("releasing the desktop");
}

int main(void)
{
    ghsemPDEV = EngCreateSemaphore();
    InitDriver(&DisplayDriver, LDEV_DEVICE_DISPLAY, FALSE);
    InitDriver(&XddmDriver, LDEV_DEVICE_DISPLAY, TRUE);
    InitDriver(&MetaDriver, LDEV_DEVICE_META, FALSE);
    Single(FALSE);
    Single(TRUE);
    Multi(FALSE);
    Multi(TRUE);
    return HOST_CHECK_DONE();
}
