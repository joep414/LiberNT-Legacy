/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display driver may describe a bitmap in its own memory with a width and an address that are placeholders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/eng/surface.c"
#include <hostrt.h>

#define PLACEHOLDER 0x0BADF00D

PPALETTE appalSurfaceDefault[11];

static struct { SURFACE Surface; UCHAR Bits[256]; } Object;

POBJ NTAPI GDIOBJ_AllocObjWithHandle(ULONG Type, ULONG Size)
{
    HOST_CHECK(Size <= sizeof(Object));
    RtlZeroMemory(&Object, sizeof(Object));
    return Size <= sizeof(Object) ? (POBJ)&Object : NULL;
}

static void
Run(const char *Case, ULONG Width, ULONG Height, ULONG Line, ULONG Size, PVOID Bits, BOOL Made, LONG Delta)
{
    PSURFACE psurf = SURFACE_AllocSurface(STYPE_BITMAP, Width, Height, BMF_8BPP, BMF_TOPDOWN, Line, Size, Bits);

    HOST_CHECK_MSG((psurf != NULL) == Made, "%s: %s", Case, psurf ? "made" : "refused");
    if (psurf == NULL || !Made)
        return;
    HOST_CHECK_MSG(psurf->SurfObj.pvBits == Bits && psurf->SurfObj.pvScan0 == Bits && psurf->SurfObj.lDelta == Delta &&
                   psurf->SurfObj.sizlBitmap.cx == (LONG)Width && psurf->SurfObj.sizlBitmap.cy == (LONG)Height,
                   "%s: bits %p, line %d", Case, psurf->SurfObj.pvBits, (int)psurf->SurfObj.lDelta);
}

int main(void)
{
    static UCHAR Pixels[64];
    PVOID Placeholder = (PVOID)(ULONG_PTR)PLACEHOLDER;

    Run("a placeholder width on a tall screen", 640, 4095, PLACEHOLDER, 0, Placeholder, TRUE, 0x0BADF010);
    Run("a placeholder width on one line", 640, 1, PLACEHOLDER, 0, Placeholder, TRUE, 0x0BADF010);
    Run("the real width of a driver", 8, 8, 8, 0, Pixels, TRUE, 8);
    Run("a buffer with its size", 8, 8, 8, sizeof(Pixels), Pixels, TRUE, 8);
    Run("a buffer that is too small", 8, 9, 8, sizeof(Pixels), Pixels, FALSE, 0);
    Run("a buffer with its size and a width that does not fit", 640, 4095, PLACEHOLDER, MAXULONG, Pixels, FALSE, 0);
    Run("bits without a width or a size that do not fit", 0x100000, 0x10000, 0, 0, Pixels, FALSE, 0);
    Run("no bits and a size that does not fit", 0x100000, 0x10000, 0, 0, NULL, FALSE, 0);
    return HOST_CHECK_DONE();
}
