/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The software pointer waits for the drawing engine before it reads or writes the screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/mouse.c"
#include <hostrt.h>

static PDEVOBJ Pdev;
static SURFACE Screen, Save, Mask;
static SERVERINFO ServerInfo;
PSERVERINFO gpsi = &ServerInfo;
static ULONG Bits[64], Blits;
static BOOL EngineBusy;

BOOL FASTCALL RECTL_bUnionRect(RECTL *prclDst, const RECTL *prcl1, const RECTL *prcl2)
{
    *prclDst = (RECTL){ min(prcl1->left, prcl2->left), min(prcl1->top, prcl2->top), max(prcl1->right, prcl2->right), max(prcl1->bottom, prcl2->bottom) };
    return TRUE;
}

static VOID APIENTRY
SynchronizeSurface(SURFOBJ *pso, RECTL *prcl, FLONG fl)
{
    HOST_CHECK(pso == &Screen.SurfObj);
    /* A flush or a report of changed pixels does not make a driver wait */
    if (fl == 0)
        EngineBusy = FALSE;
}

BOOL APIENTRY
EngBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prclTrg, POINTL *pptlSrc,
          POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush, ROP4 rop4)
{
    HOST_CHECK(psoTrg == &Screen.SurfObj || psoSrc == &Screen.SurfObj);
    HOST_CHECK_MSG(!EngineBusy, "blit %u touches the screen while the engine draws", Blits);
    Blits++;
    return TRUE;
}

static VOID
Reset(VOID)
{
    RtlZeroMemory(&Pdev, sizeof(Pdev));
    Screen.SurfObj = (SURFOBJ){ .hdev = (HDEV)&Pdev, .iType = STYPE_BITMAP, .pvScan0 = Bits, .sizlBitmap = { 640, 480 } };
    Screen.flags = HOOK_BITBLT | HOOK_SYNCHRONIZE;
    Pdev.pSurface = &Screen;
    Pdev.flFlags = PDEV_SOFTWARE_POINTER;
    Pdev.DriverFunctions.SynchronizeSurface = SynchronizeSurface;
    Pdev.Pointer.psurfSave = &Save;
    Pdev.Pointer.psurfMask = &Mask;
    Pdev.Pointer.Size = (SIZEL){ 32, 32 };
    Pdev.Pointer.Enabled = TRUE;
    Pdev.Pointer.Exclude = (RECTL){ 100, 100, 132, 132 };
    Pdev.ptlPointer = (POINTL){ 100, 100 };
    ServerInfo.ptCursor = (POINT){ 100, 100 };
    Blits = 0;
}

int
main(void)
{
    /* A scroll: the pointer is hidden, the driver queues a copy, and the pointer comes back */
    Reset();
    EngineBusy = TRUE;
    MouseSafetyOnDrawStart(&Pdev, 0, 0, 640, 480);
    HOST_CHECK_MSG(Blits == 1 && !Pdev.Pointer.Enabled, "%u blit(s) hide the pointer", Blits);
    EngineBusy = TRUE;
    MouseSafetyOnDrawEnd(&Pdev, TRUE);
    HOST_CHECK_MSG(Blits == 4 && Pdev.Pointer.Enabled, "%u blit(s) hide and show the pointer", Blits);

    /* A move while the engine still draws */
    Reset();
    EngineBusy = TRUE;
    EngMovePointer(&Screen.SurfObj, 300, 300, &Pdev.Pointer.Exclude);
    HOST_CHECK_MSG(Blits == 4, "%u blit(s) move the pointer", Blits);
    return HOST_CHECK_DONE();
}
