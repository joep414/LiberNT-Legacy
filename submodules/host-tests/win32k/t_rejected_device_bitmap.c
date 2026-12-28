/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A driver bitmap that GDI turns down goes back to the driver exactly once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/eng/devbmp.c"
#include <hostrt.h>

static PDEVOBJ Pdev;
static SURFACE Bitmap;
static ULONG Deleted, Objects;

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { }
static VOID APIENTRY DriverDelete(DHSURF dhsurf) { HOST_CHECK(dhsurf == (DHSURF)(ULONG_PTR)0x55); Deleted++; }

PGDIOBJ NTAPI
GDIOBJ_ShareLockObj(HGDIOBJ Handle, DWORD Type)
{
    return &Bitmap.BaseObject;
}

VOID NTAPI GDIOBJ_vDereferenceObject(POBJ Object) { }

BOOL NTAPI
GreDeleteObject(HGDIOBJ Handle)
{
    HOST_CHECK_MSG(Bitmap.SurfObj.dhsurf == NULL, "cleanup would have to find the driver's bitmap");
    Objects++;
    return TRUE;
}

static void
Run(const char *What, HDEV Device)
{
    RtlZeroMemory(&Bitmap, sizeof(Bitmap));
    Bitmap.flags = DRIVER_CREATED_SURFACE;
    Bitmap.SurfObj.dhsurf = (DHSURF)(ULONG_PTR)0x55;
    Bitmap.SurfObj.hdev = Device;
    Deleted = Objects = 0;

    DEVBMP_vDeleteRejected(&Pdev, (HBITMAP)(ULONG_PTR)0x1234);
    HOST_CHECK_MSG(Deleted == 1 && Objects == 1, "%s: driver %u, object %u", What, (unsigned)Deleted, (unsigned)Objects);
}

int main(void)
{
    Pdev.pfn.DeleteDeviceBitmap = DriverDelete;
    Run("not associated", NULL);
    Run("associated, wrong size", (HDEV)&Pdev);
    return HOST_CHECK_DONE();
}
