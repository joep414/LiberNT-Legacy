/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Copies between surfaces of different depths keep or flip the picture as asked
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/dib/dib4bpp.c"
#include "subsystems/win/win32k/gdi/dib/dib8bpp.c"
#include "subsystems/win/win32k/gdi/dib/dib16bpp.c"
#define NICEPIXEL32 NICEPIXEL32_24BPP
#include "subsystems/win/win32k/gdi/dib/dib24bpp.c"
#undef NICEPIXEL32
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>

#define W 8
#define H 6
#define GUARD 4

typedef struct
{
    ULONG Format, Bits;
    BOOLEAN (*Copy)(PBLTINFO BltInfo);
} DEPTH;

unsigned char notmask[2] = { 0x0f, 0xf0 };
unsigned char altnotmask[2] = { 0xf0, 0x0f };

static ULONG Reads, Mask;

/* The color carries the position of its pixel */
ULONG NTAPI XLATEOBJ_iXlate(XLATEOBJ *pxlo, ULONG iColor)
{
    Reads++;
    return iColor & Mask;
}

static void Copy(const DEPTH *From, const DEPTH *To, BOOLEAN Vertical, BOOLEAN Horizontal)
{
    BYTE Source[(H + 2 * GUARD) * W * 4], Dest[H * W * 4];
    SURFOBJ soSource, soDest;
    XLATEOBJ xlo;
    BLTINFO Info;
    LONG x, y;

    Mask = To->Bits == 4 ? 0xF : 0xFF;
    memset(Source, 0xEE, sizeof(Source));
    memset(Dest, 0xDD, sizeof(Dest));
    for (y = 0; y < H; y++)
    {
        for (x = 0; x < W; x++)
        {
            BYTE *Pixel = Source + ((y + GUARD) * W + x) * From->Bits / 8;
            memset(Pixel, 0, From->Bits / 8);
            Pixel[0] = (BYTE)(y * W + x + y);
        }
    }

    RtlZeroMemory(&soSource, sizeof(soSource));
    soSource.iBitmapFormat = From->Format;
    soSource.lDelta = W * From->Bits / 8;
    soSource.pvBits = soSource.pvScan0 = Source + GUARD * soSource.lDelta;
    soSource.sizlBitmap.cx = W;
    soSource.sizlBitmap.cy = H;
    RtlZeroMemory(&soDest, sizeof(soDest));
    soDest.iBitmapFormat = To->Format;
    soDest.pvBits = soDest.pvScan0 = Dest;
    soDest.lDelta = W * To->Bits / 8;
    soDest.sizlBitmap = soSource.sizlBitmap;
    RtlZeroMemory(&xlo, sizeof(xlo));

    RtlZeroMemory(&Info, sizeof(Info));
    Info.SourceSurface = &soSource;
    Info.DestSurface = &soDest;
    Info.XlateSourceToDest = &xlo;
    Info.DestRect.left = Horizontal ? W : 0;
    Info.DestRect.right = Horizontal ? 0 : W;
    Info.DestRect.top = Vertical ? H : 0;
    Info.DestRect.bottom = Vertical ? 0 : H;

    Reads = 0;
    HOST_CHECK(To->Copy(&Info));
    HOST_CHECK(Reads == W * H);
    for (y = 0; y < H; y++)
    {
        for (x = 0; x < W; x++)
        {
            LONG Row = Vertical ? H - 1 - y : y;
            ULONG Expected = (Row * W + (Horizontal ? W - 1 - x : x) + Row) & Mask;
            ULONG Index = y * W + x;
            ULONG Actual = To->Bits == 4 ? (Dest[Index / 2] >> (Index & 1 ? 0 : 4)) & 0xF : Dest[Index * To->Bits / 8];

            HOST_CHECK_MSG(Actual == Expected, "%u to %u bpp, flips %d %d: (%d,%d) is %u, expected %u",
                           (unsigned)From->Bits, (unsigned)To->Bits, Vertical, Horizontal, (int)x, (int)y,
                           (unsigned)Actual, (unsigned)Expected);
        }
    }
}

int main(void)
{
    static const DEPTH Depths[] =
    {
        { BMF_4BPP, 4, DIB_4BPP_BitBltSrcCopy }, { BMF_8BPP, 8, DIB_8BPP_BitBltSrcCopy },
        { BMF_16BPP, 16, DIB_16BPP_BitBltSrcCopy }, { BMF_24BPP, 24, DIB_24BPP_BitBltSrcCopy }, { BMF_32BPP, 32, NULL },
    };
    ULONG From, To, Flips;

    for (From = 1; From < RTL_NUMBER_OF(Depths); From++)
        for (To = 0; To < RTL_NUMBER_OF(Depths) - 1; To++)
            for (Flips = 0; Flips < 4 && From != To; Flips++)
                Copy(&Depths[From], &Depths[To], (Flips & 1) != 0, (Flips & 2) != 0);
    return HOST_CHECK_DONE();
}
