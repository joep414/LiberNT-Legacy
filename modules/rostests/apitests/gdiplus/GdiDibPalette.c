/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Tests for the color table of GdipCreateBitmapFromGdiDib
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#include <objbase.h>
#include <gdiplus.h>
#include <apitest.h>

static ARGB ColorOf(UINT Index)
{
    return 0xff000000 | (Index & 1) * 0x700000 | (0x101010 + (Index & 0x7f) * 0x000101);
}

static void TestDepth(WORD BitCount, DWORD ColorsUsed, DWORD HeaderSize)
{
    struct { BITMAPV4HEADER Header; RGBQUAD Colors[300]; } Dib;
    struct { UINT Flags, Count; ARGB Entries[256]; } Palette;
    UINT Full = 1 << BitCount, Count = min(ColorsUsed ? ColorsUsed : Full, Full), Index, n;
    BYTE Bits[8] = { 0 };
    DWORD *Colors;
    GpBitmap *Bitmap = NULL;
    GpGraphics *Graphics;
    ARGB Color;
    INT Size;

    winetest_push_context("%u bpp, %lu colors, header %lu", BitCount, ColorsUsed, HeaderSize);
    ZeroMemory(&Dib, sizeof(Dib));
    Dib.Header.bV4Size = HeaderSize;
    Dib.Header.bV4Width = 1;
    Dib.Header.bV4Height = 2;
    Dib.Header.bV4Planes = 1;
    Dib.Header.bV4BitCount = BitCount;
    Dib.Header.bV4ClrUsed = ColorsUsed;
    /* The reserved byte is not an alpha value */
    Colors = (DWORD *)((BYTE *)&Dib + HeaderSize);
    for (n = 0; n < 262; n++)
        Colors[n] = (ColorOf(n) & 0xffffff) | 0x20000000;
    /* The top row is the last index, the bottom row the first */
    Index = Full - 1;
    Bits[4] = Index << (8 - BitCount);

    ok_int(GdipCreateBitmapFromGdiDib((BITMAPINFO *)&Dib, Bits, &Bitmap), Ok);
    ok_int(GdipGetImagePaletteSize((GpImage *)Bitmap, &Size), Ok);
    ok_int(Size, 2 * sizeof(UINT) + Count * sizeof(ARGB));
    ZeroMemory(&Palette, sizeof(Palette));
    ok_int(GdipGetImagePalette((GpImage *)Bitmap, (ColorPalette *)&Palette, Size), Ok);
    ok_int(Palette.Flags, 0);
    ok_int(Palette.Count, Count);
    for (n = 0; n < Count && Palette.Entries[n] == ColorOf(n); n++);
    ok(n == Count, "color %u is %08lx, expected %08lx\n", n, Palette.Entries[n], ColorOf(n));

    ok_int(GdipBitmapGetPixel(Bitmap, 0, 1, &Color), Ok);
    ok_hex(Color, ColorOf(0));
    /* Pixels without a color are black */
    ok_int(GdipBitmapGetPixel(Bitmap, 0, 0, &Color), Ok);
    ok_hex(Color, Index < Count ? ColorOf(Index) : 0xff000000);

    if (Count == Full)
    {
        HDC Screen = GetDC(NULL), Dc = CreateCompatibleDC(Screen);
        HBITMAP Target = CreateCompatibleBitmap(Screen, 40, 20);
        HGDIOBJ Old = SelectObject(Dc, Target);

        ok_int(GdipCreateFromHDC(Dc, &Graphics), Ok);
        ok_int(GdipDrawImageRectRectI(Graphics, (GpImage *)Bitmap, 0, 0, 40, 20, 0, 1, 1, 1, UnitPixel, NULL, NULL, NULL), Ok);
        GdipDeleteGraphics(Graphics);
        ok_hex(GetPixel(Dc, 0, 0), 0x101010);
        SelectObject(Dc, Old);
        DeleteObject(Target);
        DeleteDC(Dc);
        ReleaseDC(NULL, Screen);
    }
    GdipDisposeImage((GpImage *)Bitmap);
    winetest_pop_context();
}

START_TEST(GdiDibPalette)
{
    static const WORD Depths[] = { 1, 4, 8 };
    static const DWORD Headers[] = { sizeof(BITMAPINFOHEADER), sizeof(BITMAPV4HEADER) };
    struct GdiplusStartupInput Input = { 1 };
    ULONG_PTR Token;
    UINT n, h;

    ok_int(GdiplusStartup(&Token, &Input, NULL), Ok);
    for (h = 0; h < _countof(Headers); h++)
    {
        for (n = 0; n < _countof(Depths); n++)
        {
            TestDepth(Depths[n], 0, Headers[h]);
            TestDepth(Depths[n], 1, Headers[h]);
            TestDepth(Depths[n], 1 << Depths[n], Headers[h]);
            TestDepth(Depths[n], (1 << Depths[n]) + 5, Headers[h]);
        }
    }
    GdiplusShutdown(Token);
}
