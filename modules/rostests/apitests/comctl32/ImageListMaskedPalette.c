/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ImageList_AddMasked clears the masked pixels of bitmaps with a color table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

#define SIZE 16
#define KEY RGB(255, 0, 255)
#define KEY_INDEX 3
#define BACKGROUND 0x808080

/* The first entry is black in one table and not in the other */
static const DWORD g_Colors[2][6] =
{
    { 0x000000, 0x00ff00, 0x0000ff, 0xff00ff, 0xffffff, 0xff0000 },
    { 0xff0000, 0x00ff00, 0x0000ff, 0xff00ff, 0xffffff, 0x000000 },
};

static BYTE GetIndex(const BYTE *Row, WORD Bpp, UINT x)
{
    return Bpp == 8 ? Row[x] : (x & 1) ? Row[x / 2] & 15 : Row[x / 2] >> 4;
}

static void TestTable(WORD Bpp, DWORD Used, UINT Table, UINT Flags)
{
    struct { BITMAPINFOHEADER Header; DWORD Colors[256]; } Info = { { sizeof(BITMAPINFOHEADER), SIZE, -SIZE, 1, Bpp, BI_RGB } };
    HBITMAP Bitmap, Target, OldTarget;
    RGBQUAD Colors[6];
    HIMAGELIST List;
    DWORD *Pixels;
    BYTE *Bits;
    UINT x, y;
    HDC hdc;

    Info.Header.biClrUsed = Used;
    CopyMemory(Info.Colors, g_Colors[Table], sizeof(g_Colors[Table]));
    Bitmap = CreateDIBSection(NULL, (BITMAPINFO *)&Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ZeroMemory(&Info, sizeof(Info));
    Info.Header.biSize = sizeof(Info.Header);
    Info.Header.biWidth = SIZE;
    Info.Header.biHeight = -SIZE;
    Info.Header.biPlanes = 1;
    Info.Header.biBitCount = 32;
    Target = CreateDIBSection(NULL, (BITMAPINFO *)&Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    List = ImageList_Create(SIZE, SIZE, Flags, 1, 1);
    hdc = CreateCompatibleDC(NULL);
    ok(Bitmap && Target && List && hdc, "Setup failed\n");
    if (!Bitmap || !Target || !List || !hdc)
        return;

    for (y = 0; y < SIZE; y++)
    {
        for (x = 0; x < SIZE; x++)
        {
            if (Bpp == 8)
                Bits[y * SIZE + x] = x % 6;
            else
                Bits[y * SIZE / 2 + x / 2] |= (x & 1) ? x % 6 : (x % 6) << 4;
            Pixels[y * SIZE + x] = BACKGROUND;
        }
    }

    ok_int(ImageList_AddMasked(List, Bitmap, KEY), 0);
    GdiFlush();
    for (x = 0; x < 6; x++)
    {
        BYTE Index = GetIndex(Bits, Bpp, x);
        ok(Index == (x == KEY_INDEX ? 0 : x), "Pixel %u has index %u\n", x, Index);
    }

    OldTarget = SelectObject(hdc, Bitmap);
    ok_int(GetDIBColorTable(hdc, 0, 6, Colors), 6);
    ok(!memcmp(Colors, g_Colors[Table], sizeof(Colors)), "The color table changed\n");

    if (Table == 0)
    {
        SelectObject(hdc, Target);
        ok_int(ImageList_Draw(List, 0, hdc, 0, 0, ILD_TRANSPARENT), TRUE);
        GdiFlush();
        for (x = 0; x < 6; x++)
        {
            DWORD Expected = x == KEY_INDEX ? BACKGROUND : g_Colors[Table][x];
            ok((Pixels[x] & 0xffffff) == Expected, "Pixel %u is 0x%06lx\n", x, Pixels[x] & 0xffffff);
        }
    }

    SelectObject(hdc, OldTarget);
    DeleteDC(hdc);
    ImageList_Destroy(List);
    DeleteObject(Target);
    DeleteObject(Bitmap);
}

START_TEST(ImageListMaskedPalette)
{
    static const UINT Flags[] = { ILC_COLOR, ILC_COLOR24, ILC_COLOR32 };
    static const struct { WORD Bpp; DWORD Used; } Formats[] = { { 4, 0 }, { 8, 0 }, { 8, 6 }, { 8, 16 } };
    UINT i, j, Table;

    InitCommonControls();
    for (i = 0; i < ARRAYSIZE(Formats); i++)
    {
        for (j = 0; j < ARRAYSIZE(Flags); j++)
        {
            for (Table = 0; Table < ARRAYSIZE(g_Colors); Table++)
            {
                winetest_push_context("%u bpp, %lu colors, flags 0x%x, table %u",
                                      Formats[i].Bpp, Formats[i].Used, Flags[j], Table);
                TestTable(Formats[i].Bpp, Formats[i].Used, Table, Flags[j] | ILC_MASK);
                winetest_pop_context();
            }
        }
    }
}
