/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The display driver hears of the pixels of an erased software pointer before the drawing that erased it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/mouse.c"
#include <hostrt.h>

static PDEVOBJ Pdev;
static SURFACE Surface;
static ULONG Bits[64], Reports, HardwareMoves;

static VOID APIENTRY
SynchronizeSurface(SURFOBJ *pso, RECTL *prcl, FLONG fl)
{
    HOST_CHECK(pso == &Surface.SurfObj);
    /* The wait for the engine before the pointer is erased */
    if (fl == 0)
        return;
    Reports++;
    HOST_CHECK(!Pdev.Pointer.Enabled);
    HOST_CHECK_MSG(fl == DSS_RESERVED, "reported with the flags %#x", (ULONG)fl);
    HOST_CHECK(prcl != &Pdev.Pointer.Exclude);
    HOST_CHECK(RtlEqualMemory(prcl, &Pdev.Pointer.Exclude, sizeof(*prcl)));
}

static VOID APIENTRY
MoveHardwarePointer(SURFOBJ *pso, LONG x, LONG y, RECTL *prcl)
{
    HOST_CHECK(pso == &Surface.SurfObj && x == -1 && y == -1);
    HardwareMoves++;
}

static VOID
Draw(const char *Name, FLONG Pointer, FLONG Hooks, LONG Left, LONG Top, ULONG Expected)
{
    BOOL Touches = Left <= 30, Software = Pointer == PDEV_SOFTWARE_POINTER;

    RtlZeroMemory(&Pdev, sizeof(Pdev));
    RtlZeroMemory(&Surface, sizeof(Surface));
    Surface.SurfObj.hdev = (HDEV)&Pdev;
    Surface.SurfObj.iType = STYPE_BITMAP;
    Surface.SurfObj.pvScan0 = Bits;
    Surface.flags = Hooks;
    Pdev.pSurface = &Surface;
    Pdev.flFlags = Pointer;
    Pdev.pfnMovePointer = MoveHardwarePointer;
    Pdev.DriverFunctions.SynchronizeSurface = SynchronizeSurface;
    Pdev.Pointer.Enabled = TRUE;
    Pdev.Pointer.Exclude = (RECTL){ 10, 20, 30, 40 };
    Reports = HardwareMoves = 0;

    MouseSafetyOnDrawStart(&Pdev, Left, Top, 60, 60);
    HOST_CHECK_MSG(Reports == Expected, "%s: %u report(s), not %u", Name, Reports, Expected);
    HOST_CHECK_MSG(Pdev.Pointer.Enabled == !(Touches && Software), "%s: the software pointer is drawn %u", Name, Pdev.Pointer.Enabled);
    HOST_CHECK_MSG(HardwareMoves == (Touches && !Software), "%s: %u hardware move(s)", Name, HardwareMoves);
    HOST_CHECK_MSG((Pdev.Pointer.psoSafetyBatch != NULL) == Expected, "%s: batch %p", Name, Pdev.Pointer.psoSafetyBatch);
}

int
main(void)
{
    Draw("software pointer", PDEV_SOFTWARE_POINTER, HOOK_BITBLT | HOOK_SYNCHRONIZE, 0, 0, 1);
    Draw("hardware pointer", PDEV_HARDWARE_POINTER, HOOK_BITBLT | HOOK_SYNCHRONIZE, 0, 0, 0);
    Draw("driver that takes no reports", PDEV_SOFTWARE_POINTER, HOOK_BITBLT, 0, 0, 0);
    Draw("drawing beside the pointer", PDEV_SOFTWARE_POINTER, HOOK_BITBLT | HOOK_SYNCHRONIZE, 50, 50, 0);
    return HOST_CHECK_DONE();
}
