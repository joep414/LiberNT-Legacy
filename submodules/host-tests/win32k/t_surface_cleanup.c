/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DrvDeleteDeviceBitmap is not called for a surface that DrvCreateDeviceBitmap did not make
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/eng/surface.c"
#include <hostrt.h>

static PDEVOBJ Pdev;
static SURFACE Surface;
static ULONG Deleted;

static VOID APIENTRY DriverDelete(DHSURF dhsurf) { Deleted++; }

BOOLEAN DEVBMP_bDelete(PSURFACE psurf)
{
    if (psurf->leDeviceBitmap.Flink == NULL)
        return FALSE;
    Pdev.pfn.DeleteDeviceBitmap(psurf->SurfObj.dhsurf);
    psurf->SurfObj.dhsurf = NULL;
    psurf->leDeviceBitmap.Flink = NULL;
    return TRUE;
}

static void
Run(const char *What, USHORT Type, BOOL FromDriverCreate, ULONG Expected)
{
    RtlZeroMemory(&Surface, sizeof(Surface));
    Surface.flags = DRIVER_CREATED_SURFACE;
    Surface.SurfObj.iType = Type;
    Surface.SurfObj.dhsurf = (DHSURF)(ULONG_PTR)0x55;
    Surface.SurfObj.hdev = (HDEV)&Pdev;
    if (FromDriverCreate)
        InitializeListHead(&Surface.leDeviceBitmap);
    Deleted = 0;

    SURFACE_vCleanup(&Surface);
    HOST_CHECK_MSG(Deleted == Expected, "%s: the driver was asked %u times, expected %u", What, (unsigned)Deleted, (unsigned)Expected);
}

int main(void)
{
    Pdev.pfn.DeleteDeviceBitmap = DriverDelete;
    Run("bitmap from DrvCreateDeviceBitmap", STYPE_DEVBITMAP, TRUE, 1);
    Run("screen made with EngCreateDeviceBitmap", STYPE_DEVBITMAP, FALSE, 0);
    Run("screen made with EngCreateDeviceSurface", STYPE_DEVICE, FALSE, 0);
    return HOST_CHECK_DONE();
}
