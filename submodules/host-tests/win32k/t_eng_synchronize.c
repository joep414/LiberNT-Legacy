/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The engine waits for the device before it draws on or reads from a surface that hooks synchronization
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/engmisc.c"
static inline unsigned char _rotr8(unsigned char Value, unsigned char Shift) { Shift &= 7; return (unsigned char)((Value >> Shift) | (Value << ((8 - Shift) & 7))); }
#include "subsystems/win/win32k/gdi/eng/bitblt.c"
#include "subsystems/win/win32k/gdi/eng/copybits.c"
#include "subsystems/win/win32k/gdi/eng/surface.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>

static char Log[256];
static SURFOBJ *SyncedSurface;
static RECTL SyncedRect;

static VOID Note(const char *What)
{
    strcat(Log, What);
    strcat(Log, ";");
}

static VOID APIENTRY SynchronizeSurface(SURFOBJ *pso, RECTL *prcl, FLONG fl)
{
    Note(fl == 0 ? "sync" : "sync with a flag");
    SyncedSurface = pso;
    if (prcl != NULL)
        SyncedRect = *prcl;
}

static VOID APIENTRY Synchronize(DHPDEV dhpdev, RECTL *prcl)
{
    Note(dhpdev == (DHPDEV)0x5eed ? "sync pdev" : "sync another pdev");
}

static BOOLEAN CopySource(PBLTINFO Info)
{
    Note("draw");
    return TRUE;
}

static BOOLEAN Blt(PBLTINFO Info)
{
    Note("draw");
    return TRUE;
}

static BOOLEAN ColorFill(SURFOBJ *pso, RECTL *prcl, ULONG iColor)
{
    Note("draw");
    return TRUE;
}

BOOL APIENTRY FillSolid(SURFOBJ *pso, PRECTL pRect, ULONG iColor)
{
    Note("draw");
    return TRUE;
}

SURFOBJ *NTAPI EBRUSHOBJ_psoMask(EBRUSHOBJ *pebo)
{
    return NULL;
}

DIB_FUNCTIONS DibFunctionsForBitmapFormat[BMF_8RLE + 1];

static SURFACE Screen, Memory;
static PDEVOBJ Device;
static BYTE Bits[64 * 64], Other[64 * 64];

static VOID Check(const char *Name, const char *Want)
{
    HOST_CHECK_MSG(strcmp(Log, Want) == 0, "%s: did \"%s\", should do \"%s\"", Name, Log, Want);
    Log[0] = 0;
}

static VOID CheckRect(const char *Name, SURFOBJ *pso, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    HOST_CHECK_MSG(SyncedSurface == pso && SyncedRect.left == Left && SyncedRect.top == Top &&
                       SyncedRect.right == Right && SyncedRect.bottom == Bottom,
                   "%s: synchronized the wrong area", Name);
    SyncedSurface = NULL;
    RtlZeroMemory(&SyncedRect, sizeof(SyncedRect));
}

static VOID Init(SURFACE *Surface, BYTE *Pixels, HDEV hdev, FLONG Flags)
{
    Surface->SurfObj.iType = STYPE_BITMAP;
    Surface->SurfObj.iBitmapFormat = BMF_8BPP;
    Surface->SurfObj.sizlBitmap.cx = Surface->SurfObj.sizlBitmap.cy = 64;
    Surface->SurfObj.pvScan0 = Surface->SurfObj.pvBits = Pixels;
    Surface->SurfObj.lDelta = 64;
    Surface->SurfObj.hdev = hdev;
    Surface->SurfObj.dhpdev = (DHPDEV)0x5eed;
    Surface->flags = Flags;
}

int main(void)
{
    RECTL r = { 8, 4, 24, 12 };
    POINTL p = { 2, 3 };
    BRUSHOBJ Solid = { 7 };

    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_BitBltSrcCopy = CopySource;
    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_BitBlt = Blt;
    DibFunctionsForBitmapFormat[BMF_8BPP].DIB_ColorFill = ColorFill;
    Device.DriverFunctions.SynchronizeSurface = SynchronizeSurface;
    Device.DriverFunctions.Synchronize = Synchronize;
    Init(&Screen, Bits, (HDEV)&Device, HOOK_BITBLT | HOOK_COPYBITS | HOOK_SYNCHRONIZE);
    Init(&Memory, Other, NULL, 0);

    EngBitBlt(&Screen.SurfObj, &Memory.SurfObj, NULL, NULL, NULL, &r, &p, NULL, NULL, NULL,
              ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY));
    Check("EngBitBlt onto the screen", "sync;draw;");
    EngBitBlt(&Screen.SurfObj, NULL, NULL, NULL, NULL, &r, NULL, NULL, &Solid, NULL, ROP4_FROM_INDEX(R3_OPINDEX_PATCOPY));
    CheckRect("EngBitBlt fill", &Screen.SurfObj, 8, 4, 24, 12);
    Check("EngBitBlt fill", "sync;draw;");
    EngBitBlt(&Memory.SurfObj, &Screen.SurfObj, NULL, NULL, NULL, &r, &p, NULL, NULL, NULL,
              ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY));
    CheckRect("EngBitBlt from the screen", &Screen.SurfObj, 2, 3, 18, 11);
    Check("EngBitBlt from the screen", "sync;draw;");
    EngBitBlt(&Memory.SurfObj, &Memory.SurfObj, NULL, NULL, NULL, &r, &p, NULL, NULL, NULL,
              ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY));
    Check("EngBitBlt between bitmaps", "draw;");

    EngCopyBits(&Screen.SurfObj, &Memory.SurfObj, NULL, NULL, &r, &p);
    CheckRect("EngCopyBits onto the screen", &Screen.SurfObj, 8, 4, 24, 12);
    Check("EngCopyBits onto the screen", "sync;draw;");
    EngCopyBits(&Memory.SurfObj, &Screen.SurfObj, NULL, NULL, &r, &p);
    CheckRect("EngCopyBits from the screen", &Screen.SurfObj, 2, 3, 18, 11);
    Check("EngCopyBits from the screen", "sync;draw;");
    EngCopyBits(&Memory.SurfObj, &Memory.SurfObj, NULL, NULL, &r, &p);
    Check("EngCopyBits between bitmaps", "draw;");

    EngEraseSurface(&Screen.SurfObj, &r, 0);
    CheckRect("EngEraseSurface", &Screen.SurfObj, 8, 4, 24, 12);
    Check("EngEraseSurface", "sync;draw;");

    Device.DriverFunctions.SynchronizeSurface = NULL;
    EngEraseSurface(&Screen.SurfObj, &r, 0);
    Check("a driver with DrvSynchronize only", "sync pdev;draw;");
    Device.DriverFunctions.SynchronizeSurface = SynchronizeSurface;

    Screen.flags &= ~HOOK_SYNCHRONIZE;
    EngEraseSurface(&Screen.SurfObj, &r, 0);
    Check("a surface that does not hook synchronization", "draw;");
    Screen.flags |= HOOK_SYNCHRONIZE;

    Device.Pointer.psoCursorBatch = &Screen.SurfObj;
    EngEraseSurface(&Screen.SurfObj, &r, 0);
    Check("the batched software pointer, already synchronized", "draw;");
    Device.Pointer.psoCursorBatch = NULL;

    return HOST_CHECK_DONE();
}
