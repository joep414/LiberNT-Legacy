/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display keeps the palette of the mode it shows when modes change and displays come and go
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "subsystems/win/win32k/gdi/eng/pdevobj.c"
#include "mdev_destroy.h"
#include <hostrt.h>

#define DEVICE_COUNT 8

typedef struct _DEVICE
{
    SURFACE Surface;
    PALETTE Palette;
    LONG PaletteLocks;
    BOOL Enabled;
} DEVICE;

static DEVICE Devices[DEVICE_COUNT];
static ULONG DeviceCount;
static LONG Held;
static LDEVOBJ Driver;
static GRAPHICS_DEVICE First, Second;
static GDI_HANDLE_TABLE Table;

PGDI_HANDLE_TABLE GdiHandleTable = &Table;
PMDEVOBJ gpmdev;
HSURF gahsurfHatch[HS_DDI_MAX];

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { Held++; }
VOID NTAPI EngAcquireSemaphoreShared(HSEMAPHORE Semaphore) { Held++; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { Held--; }
HSEMAPHORE APIENTRY EngCreateSemaphore(VOID) { return (HSEMAPHORE)&Held; }
VOID APIENTRY EngDeleteSemaphore(HSEMAPHORE Semaphore) { }
VOID APIENTRY EngUnloadImage(HANDLE Module) { }
VOID NTAPI SURFACE_vMoveRedirection(PPDEVOBJ ppdevOld, PPDEVOBJ ppdevNew) { }
VOID NTAPI EngpReleasePointer(PPDEVOBJ ppdev) { }
VOID DDRAW_vAttachDevice(PPDEVOBJ ppdev) { }
VOID DDRAW_vDetachDevice(PPDEVOBJ ppdev) { }
VOID DDRAW_vExchangeDevices(PPDEVOBJ ppdev, PPDEVOBJ ppdev2) { }
VOID DDRAW_vLoseSurfaces(PPDEVOBJ ppdev) { }
VOID NTAPI MultiDetachDisplays(DHPDEV dhpdev) { }
PPDEVOBJ NTAPI MultiScreenDevice(PPDEVOBJ ppdev) { return ppdev; }
DWORD EngpGetDisplayDriverAccelerationLevel(PGRAPHICS_DEVICE pGraphicsDevice) { return 0; }
UINT NTAPI UserGetSystemDpi(VOID) { return 96; }
BOOL NTAPI LDEVOBJ_bCaptureScreenMode(PGRAPHICS_DEVICE pGraphicsDevice, const DEVMODEW *pdm, PDEVMODEW *ppdm) { return FALSE; }
PLDEVOBJ NTAPI LDEVOBJ_pLoadDriver(PWSTR Name, ULONG Type) { return &Driver; }
PLDEVOBJ NTAPI LDEVOBJ_pLoadInternal(PFN_DrvEnableDriver Enable, ULONG Type) { return &Driver; }

static VOID CountPaletteLock(PVOID Object, LONG Change)
{
    ULONG i;

    for (i = 0; i < DEVICE_COUNT; i++)
    {
        if (Object == &Devices[i].Palette)
            Devices[i].PaletteLocks += Change;
    }
}

PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ Object, DWORD Type)
{
    CountPaletteLock(Object, 1);
    return (PGDIOBJ)Object;
}

VOID NTAPI GDIOBJ_vReferenceObjectByPointer(POBJ Object) { CountPaletteLock(Object, 1); }
VOID NTAPI GDIOBJ_vDereferenceObject(POBJ Object) { CountPaletteLock(Object, -1); }

static DHPDEV APIENTRY EnablePdev(DEVMODEW *Mode, LPWSTR Address, ULONG Patterns, HSURF *Surfs, ULONG CapsSize, ULONG *Caps,
                                  ULONG InfoSize, DEVINFO *Info, HDEV Hdev, LPWSTR Name, HANDLE Device)
{
    DEVICE *New = &Devices[DeviceCount++];

    HOST_CHECK(DeviceCount <= DEVICE_COUNT);
    New->Enabled = TRUE;
    Info->hpalDefault = (HPALETTE)&New->Palette;
    return (DHPDEV)New;
}

static VOID APIENTRY CompletePdev(DHPDEV Dhpdev, HDEV Hdev) { }
static HSURF APIENTRY EnableSurface(DHPDEV Dhpdev) { return (HSURF)&((DEVICE *)Dhpdev)->Surface; }
static VOID APIENTRY DisableSurface(DHPDEV Dhpdev) { }
static BOOL APIENTRY AssertMode(DHPDEV Dhpdev, BOOL Enable) { return TRUE; }

/* The driver deletes its palette here */
static VOID APIENTRY DisablePdev(DHPDEV Dhpdev)
{
    DEVICE *Device = (DEVICE *)Dhpdev;

    HOST_CHECK_MSG(Device->PaletteLocks == 0, "device %u: %d locks on the palette its driver deletes",
                   (unsigned)(Device - Devices), (int)Device->PaletteLocks);
    Device->Enabled = FALSE;
}

static VOID CheckPalette(const char *Case, PPDEVOBJ ppdev)
{
    DEVICE *Device = (DEVICE *)ppdev->dhpdev;

    HOST_CHECK_MSG(Device->Enabled && ppdev->pSurface == &Device->Surface, "%s: the surface is not the driver's", Case);
    HOST_CHECK_MSG(ppdev->devinfo.hpalDefault == (HPALETTE)&Device->Palette, "%s: the device info is not the driver's", Case);
    HOST_CHECK_MSG(ppdev->ppalSurf == &Device->Palette, "%s: the palette is of device %d, the surface of device %d", Case,
                   (int)(CONTAINING_RECORD(ppdev->ppalSurf, DEVICE, Palette) - Devices), (int)(Device - Devices));
    HOST_CHECK_MSG(Device->PaletteLocks == 1, "%s: %d locks on the palette", Case, (int)Device->PaletteLocks);
}

int main(void)
{
    PMDEVOBJ Desktop;
    PPDEVOBJ Display, Other, Added, Remaining;
    DEVMODEW Mode;
    ULONG i;

    Driver.pfn.EnablePDEV = EnablePdev;
    Driver.pfn.CompletePDEV = CompletePdev;
    Driver.pfn.DisablePDEV = DisablePdev;
    Driver.pfn.EnableSurface = EnableSurface;
    Driver.pfn.DisableSurface = DisableSurface;
    Driver.pfn.AssertMode = AssertMode;
    RtlZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmPelsWidth = 1024;
    Mode.dmPelsHeight = 768;
    Mode.dmBitsPerPel = 16;

    Display = PDEVOBJ_Create(&First, &Mode, 0, LDEV_DEVICE_DISPLAY);
    HOST_CHECK(Display != NULL && PDEVOBJ_pSurface(Display) != NULL);
    CheckPalette("a new display", Display);

    Desktop = ExAllocatePoolZero(PagedPool, sizeof(*Desktop) + sizeof(MDEVDISPLAY), GDITAG_MDEV);
    Desktop->cDev = 1;
    Desktop->ppdevGlobal = Desktop->dev[0].ppdev = Display;

    Mode.dmBitsPerPel = 32;
    Other = PDEVOBJ_Create(&First, &Mode, 0, LDEV_DEVICE_DISPLAY);
    HOST_CHECK(Other != NULL && Other != Display && PDEVOBJ_pSurface(Other) != NULL);
    HOST_CHECK(PDEVOBJ_bDynamicModeChange(Display, Other));
    CheckPalette("a new mode", Display);
    CheckPalette("the old mode", Other);
    PDEVOBJ_vRelease(Other);
    CheckPalette("a new mode after the old one is gone", Display);

    HOST_CHECK(PDEVOBJ_bAttachDisplay(&Desktop, &Second, &Mode, &Added));
    HOST_CHECK(Desktop->cDev == 2 && Desktop->ppdevGlobal == Display);
    CheckPalette("the desktop of two displays", Desktop->ppdevGlobal);
    CheckPalette("the first of two displays", Desktop->dev[0].ppdev);
    CheckPalette("the second of two displays", Desktop->dev[1].ppdev);

    HOST_CHECK(PDEVOBJ_bDetachDisplay(&Desktop, Added, &Remaining));
    HOST_CHECK(Desktop->cDev == 1 && Desktop->ppdevGlobal == Display);
    CheckPalette("the display that remains", Desktop->ppdevGlobal);

    for (i = 0; i < DeviceCount; i++)
        HOST_CHECK_MSG(Devices[i].PaletteLocks == (Devices[i].Enabled ? 1 : 0), "device %u: %d locks at the end", (unsigned)i, (int)Devices[i].PaletteLocks);
    HOST_CHECK(Held == 0);
    return HOST_CHECK_DONE();
}
