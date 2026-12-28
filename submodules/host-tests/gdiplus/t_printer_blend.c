/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GDI+ blends pictures with white for printers that cannot blend
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <objbase.h>
#include <gdiplus.h>
#include <hostcheck.h>

#define WIDTH 4
#define GREY(a, v) ((ARGB)(a) << 24 | (ARGB)(v) * 0x010101u)

typedef struct
{
    HDC hdc;
    HBITMAP blend_bitmap;
    BYTE *blend_bits;
    INT blend_width, blend_height;
} TEST_GRAPHICS;

#define GpGraphics TEST_GRAPHICS
#define CreateCompatibleDC(Dc) ((HDC)1)
#define DeleteDC(Dc) ((void)(Dc))
#define SelectObject(Dc, Object) ((HGDIOBJ)(Object))
#define GetDeviceCaps(Dc, Index) TestDeviceCaps(Index)

static ARGB Blended[WIDTH];
static BOOL CanBlend;

static int TestDeviceCaps(int Index)
{
    return Index == TECHNOLOGY ? DT_RASPRINTER : CanBlend ? SB_PIXEL_ALPHA : SB_NONE;
}

static BOOL acquire_blend_bitmap(GpGraphics *graphics, INT width, INT height)
{
    graphics->blend_bits = (BYTE *)Blended;
    graphics->blend_width = width;
    graphics->blend_height = height;
    return TRUE;
}

static void release_blend_bitmap(GpGraphics *graphics)
{
    graphics->blend_bits = NULL;
}

static void gdi_alpha_blend(GpGraphics *graphics, INT dst_x, INT dst_y, INT dst_width, INT dst_height,
                            HDC hdc, INT src_x, INT src_y, INT src_width, INT src_height)
{
}

static void convert_32bppARGB_to_32bppPARGB(UINT width, UINT height, BYTE *dst_bits, INT dst_stride,
                                            const BYTE *src_bits, INT src_stride)
{
    memset(dst_bits, 0x11, width * 4);
}

#include "printer_blend.h"

static void Check(int Line, PixelFormat Format, const ARGB *Source, const ARGB *Expected)
{
    TEST_GRAPHICS Graphics = { (HDC)2 };
    int i;

    HOST_CHECK(alpha_blend_hdc_pixels(&Graphics, 0, 0, (const BYTE *)Source, WIDTH, 1, WIDTH * 4, Format) == Ok);
    for (i = 0; i < WIDTH; i++)
        HOST_CHECK_MSG(Blended[i] == Expected[i], "line %d, pixel %d: %08x, not %08x", Line, i,
                       (unsigned)Blended[i], (unsigned)Expected[i]);
}

int main(void)
{
    static const ARGB Straight[WIDTH] = { GREY(255, 100), GREY(128, 255), GREY(128, 0), GREY(0, 77) };
    static const ARGB Premultiplied[WIDTH] = { GREY(255, 100), GREY(128, 128), GREY(128, 0), GREY(0, 0) };
    static const ARGB OnWhite[WIDTH] = { GREY(255, 100), GREY(255, 255), GREY(255, 127), GREY(255, 255) };

    Check(__LINE__, PixelFormat32bppARGB, Straight, OnWhite);
    Check(__LINE__, PixelFormat32bppPARGB, Premultiplied, OnWhite);
    CanBlend = TRUE;
    Check(__LINE__, PixelFormat32bppPARGB, Premultiplied, Premultiplied);
    return HOST_CHECK_DONE();
}
