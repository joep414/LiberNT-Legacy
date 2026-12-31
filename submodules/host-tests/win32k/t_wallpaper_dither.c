/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A wallpaper keeps its tones on a screen of 256 colors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <hostcheck.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>

typedef struct { UINT Width, Height; INT Stride, PixelFormat; void *Scan0; ULONG_PTR Reserved; } BitmapData;

#define SCREEN_DC ((HDC)1)
#define BITMAP_HANDLE ((HBITMAP)2)
#define WIDTH 67
#define HEIGHT 48

static PALETTEENTRY Palette[256];
static BYTE Screen[HEIGHT][WIDTH];
static UINT32 Source[HEIGHT][WIDTH], Original[HEIGHT][WIDTH];
static BOOL Paletted, Created;
static UINT CreatedBits;
static int Dcs, Blocks, AllocationsLeft = -1;

static BYTE Nearest(int r, int g, int b)
{
    int i, Best = 0, BestDistance = 0x7fffffff;

    for (i = 0; i < 256; i++)
    {
        int dr = Palette[i].peRed - r, dg = Palette[i].peGreen - g, db = Palette[i].peBlue - b;
        int Distance = dr * dr + dg * dg + db * db;

        if (Distance < BestDistance)
        {
            BestDistance = Distance;
            Best = i;
        }
    }
    return (BYTE)Best;
}

WINBASEAPI HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)3; }
WINBASEAPI PVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    if (AllocationsLeft == 0)
        return NULL;
    if (AllocationsLeft > 0)
        AllocationsLeft--;
    Blocks++;
    return Flags & HEAP_ZERO_MEMORY ? calloc(1, Size) : malloc(Size);
}
WINBASEAPI BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, PVOID Block) { Blocks--; free(Block); return TRUE; }

WINUSERAPI HDC WINAPI GetDC(HWND Window) { Dcs++; return SCREEN_DC; }
WINUSERAPI int WINAPI ReleaseDC(HWND Window, HDC Dc) { Dcs--; return 1; }
WINGDIAPI int WINAPI GetDeviceCaps(HDC Dc, int Index)
{
    HOST_CHECK(Index == RASTERCAPS);
    return Paletted ? RC_PALETTE : 0;
}

WINGDIAPI UINT WINAPI GetSystemPaletteEntries(HDC Dc, UINT Start, UINT Count, LPPALETTEENTRY Entries)
{
    HOST_CHECK(Paletted && Start == 0 && Count == 256);
    memcpy(Entries, Palette, sizeof(Palette));
    return 256;
}

/* Maps every pixel to the nearest color of the screen, as win32k does */
WINGDIAPI HBITMAP WINAPI CreateDIBitmap(HDC Dc, const BITMAPINFOHEADER *Header, DWORD Init, const void *Bits,
                                        const BITMAPINFO *Info, UINT Usage)
{
    LONG x, y, Stride = (Header->biWidth * Header->biBitCount + 31) / 32 * 4;

    HOST_CHECK(Dc == SCREEN_DC && Init == CBM_INIT && Usage == DIB_RGB_COLORS);
    HOST_CHECK(Header->biWidth == WIDTH && Header->biHeight == -HEIGHT && Header->biPlanes == 1);
    CreatedBits = Header->biBitCount;
    for (y = 0; y < HEIGHT; y++)
    {
        const BYTE *Row = (const BYTE *)Bits + y * Stride;

        for (x = 0; x < WIDTH; x++)
        {
            RGBQUAD c = Header->biBitCount == 8 ? Info->bmiColors[Row[x]] : ((const RGBQUAD *)Row)[x];

            Screen[y][x] = Nearest(c.rgbRed, c.rgbGreen, c.rgbBlue);
        }
    }
    Created = TRUE;
    return BITMAP_HANDLE;
}

#include "subsystems/win/win32k/user/user32/misc/wallpaperdither.c"
#include "wallpaper_bitmap.h"

static void Show(void)
{
    BitmapData Data = { WIDTH, HEIGHT, WIDTH * 4, 0, Source, 0 };

    memcpy(Original, Source, sizeof(Source));
    Created = FALSE;
    HOST_CHECK(UserCreateWallpaperBitmap(&Data) == BITMAP_HANDLE && Created && Dcs == 0 && Blocks == 0);
    HOST_CHECK_MSG(memcmp(Original, Source, sizeof(Source)) == 0, "the decoded picture was changed");
}

/* Largest difference of a channel mean over 16x16 blocks between the picture and the screen */
static int WorstTone(void)
{
    int bx, by, x, y, Worst = 0, i;

    for (by = 0; by + 16 <= HEIGHT; by += 16)
    {
        for (bx = 0; bx + 16 <= WIDTH; bx += 16)
        {
            int Sum[3] = { 0 };

            for (y = by; y < by + 16; y++)
            {
                for (x = bx; x < bx + 16; x++)
                {
                    const PALETTEENTRY *p = &Palette[Screen[y][x]];

                    Sum[0] += p->peRed - (int)((Source[y][x] >> 16) & 0xff);
                    Sum[1] += p->peGreen - (int)((Source[y][x] >> 8) & 0xff);
                    Sum[2] += p->peBlue - (int)(Source[y][x] & 0xff);
                }
            }
            for (i = 0; i < 3; i++)
                Worst = max(Worst, abs(Sum[i]) / 256);
        }
    }
    return Worst;
}

static void Fill(UINT32 Color)
{
    int x, y;

    for (y = 0; y < HEIGHT; y++)
        for (x = 0; x < WIDTH; x++)
            Source[y][x] = Color;
}

static void BuildPalette(BOOL Cube)
{
    static const BYTE Static[20][3] =
    {
        { 0, 0, 0 }, { 128, 0, 0 }, { 0, 128, 0 }, { 128, 128, 0 }, { 0, 0, 128 }, { 128, 0, 128 }, { 0, 128, 128 },
        { 192, 192, 192 }, { 192, 220, 192 }, { 166, 202, 240 }, { 255, 251, 240 }, { 160, 160, 164 },
        { 128, 128, 128 }, { 255, 0, 0 }, { 0, 255, 0 }, { 255, 255, 0 }, { 0, 0, 255 }, { 255, 0, 255 },
        { 0, 255, 255 }, { 255, 255, 255 }
    };
    int i;

    for (i = 0; i < 256; i++)
    {
        int c = i - 10, s = i < 10 ? i : i - 236;

        if (i < 10 || i >= 246)
            Palette[i] = (PALETTEENTRY){ Static[s][0], Static[s][1], Static[s][2], 0 };
        else if (!Cube)
            Palette[i] = (PALETTEENTRY){ ((i >> 5) & 7) * 255 / 7, ((i >> 3) & 3) * 255 / 3, (i & 7) * 255 / 7, 0 };
        else if (c < 216)
            Palette[i] = (PALETTEENTRY){ c / 36 * 51, c / 6 % 6 * 51, c % 6 * 51, 0 };
        else
            Palette[i] = (PALETTEENTRY){ (c - 216) * 255 / 19, (c - 216) * 255 / 19, (c - 216) * 255 / 19, 0 };
    }
}

int main(void)
{
    static const UINT32 Flat[] = { 0x1a4d80, 0x285a28, 0x7f6650, 0xe0b090, 0x101830, 0xf0f4f8 };
    int Cube, x, y, Worst;
    ULONG i;

    for (Cube = 0; Cube < 2; Cube++)
    {
        BuildPalette(Cube);
        Paletted = TRUE;
        for (i = 0; i < ARRAYSIZE(Flat); i++)
        {
            Fill(Flat[i]);
            Show();
            Worst = WorstTone();
            HOST_CHECK_MSG(Worst <= 6, "cube %d: color %06x is off by %d", Cube, (unsigned)Flat[i], Worst);
        }

        for (y = 0; y < HEIGHT; y++)
            for (x = 0; x < WIDTH; x++)
                Source[y][x] = (UINT32)(20 + x) << 16 | (60 + x + y) << 8 | (120 + 2 * y);
        Show();
        Worst = WorstTone();
        HOST_CHECK_MSG(Worst <= 6, "cube %d: the gradient is off by %d", Cube, Worst);

        /* A color the screen has stays plain, at most mixed with one that looks the same */
        for (i = 0; i < 256; i += 5)
        {
            const PALETTEENTRY p = Palette[i];
            int Other = 0;

            Fill((UINT32)p.peRed << 16 | p.peGreen << 8 | p.peBlue);
            Show();
            for (y = 0; y < HEIGHT; y++)
                for (x = 0; x < WIDTH; x++)
                    Other += abs(Palette[Screen[y][x]].peRed - p.peRed) > 7 ||
                             abs(Palette[Screen[y][x]].peGreen - p.peGreen) > 7 ||
                             abs(Palette[Screen[y][x]].peBlue - p.peBlue) > 7;
            HOST_CHECK_MSG(Other == 0, "cube %d: %d pixels of color %u are speckled", Cube, Other, (unsigned)i);
        }
    }

    /* Short of memory, the picture is still shown */
    for (i = 0; i < 2; i++)
    {
        AllocationsLeft = i;
        Show();
        HOST_CHECK(CreatedBits == 32);
    }
    AllocationsLeft = -1;
    Show();
    HOST_CHECK(CreatedBits == 8);

    /* Other screens still get the picture as it is */
    Paletted = FALSE;
    Show();
    HOST_CHECK(CreatedBits == 32);
    return HOST_CHECK_DONE();
}
