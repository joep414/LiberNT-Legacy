/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The bitmap that GDI+ keeps for blending does not grow with the shape of thin pictures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <objbase.h>
#include <gdiplus.h>
#include <assert.h>
#include <hostcheck.h>

typedef struct
{
    HBITMAP blend_bitmap;
    BYTE *blend_bits;
    INT blend_width, blend_height;
} TEST_GRAPHICS;

#define GpGraphics TEST_GRAPHICS
#define BLEND_BITMAP_KEEP_PIXELS (512 * 1024)
#define BLEND_BITMAP_SMALL_PIXELS (64 * 1024)
#define GdiFlush() ((void)0)
#define DeleteObject(Object) ((void)(Object), Bitmaps--)
#define CreateDIBSection(Dc, Info, Usage, Bits, Section, Offset) TestCreate(Info, (void **)(Bits))

static int Bitmaps, Created;
static LONGLONG Pixels;
static BYTE Bits[4];

static HBITMAP TestCreate(const BITMAPINFO *Info, void **BitsOut)
{
    Bitmaps++;
    Created++;
    Pixels = -(LONGLONG)Info->bmiHeader.biWidth * Info->bmiHeader.biHeight;
    *BitsOut = Bits;
    return (HBITMAP)(LONG_PTR)Created;
}

#include "blend_bitmap.h"

static void Use(GpGraphics *Graphics, INT Width, INT Height)
{
    HOST_CHECK(acquire_blend_bitmap(Graphics, Width, Height));
    HOST_CHECK(Graphics->blend_width >= Width && Graphics->blend_height >= Height);
    HOST_CHECK_MSG(Pixels <= max(4 * (LONGLONG)Width * Height, BLEND_BITMAP_SMALL_PIXELS), "%lld pixels for %d x %d",
                   (long long)Pixels, Width, Height);
    release_blend_bitmap(Graphics);
}

int main(void)
{
    TEST_GRAPHICS Graphics = { 0 };
    int Before;

    Use(&Graphics, 400, 300);
    Use(&Graphics, 200, 400);
    HOST_CHECK(Graphics.blend_width == 400 && Graphics.blend_height == 400);
    Before = Created;
    Use(&Graphics, 400, 400);
    HOST_CHECK(Created == Before);
    Use(&Graphics, 8, 600);
    HOST_CHECK(Created == Before + 1);
    Use(&Graphics, 100, 600);
    Use(&Graphics, 8, 600);
    Use(&Graphics, 30, 30);
    HOST_CHECK(Created == Before + 2);
    Use(&Graphics, 1280, 4);
    Use(&Graphics, 4, 1024);
    HOST_CHECK(Graphics.blend_bitmap && Bitmaps == 1);
    Use(&Graphics, 1024, 1024);
    HOST_CHECK(!Graphics.blend_bitmap && Bitmaps == 0);
    return HOST_CHECK_DONE();
}
