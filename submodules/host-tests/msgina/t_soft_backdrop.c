/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The blurred sign-in background, drawn from a small grid
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int BOOL;
typedef uint8_t BYTE;
typedef uint32_t UINT32;
typedef uint64_t ULONGLONG;
typedef size_t SIZE_T;
typedef void *HBITMAP;

#define TRUE 1
#define FALSE 0
#define HEAP_ZERO_MEMORY 8
#define ASSERT assert
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define GetProcessHeap() NULL
#define HeapAlloc(heap, flags, size) TestAlloc(size)
#define HeapFree(heap, flags, ptr) TestFree(ptr)
#define DeleteObject TestDeleteObject
#define CreateDib TestCreateDib

static int Blocks, Bitmaps, BitmapsLeft;
static BOOL FailAlloc;

static void *TestAlloc(SIZE_T Size)
{
    if (FailAlloc)
        return NULL;
    Blocks++;
    return calloc(1, Size);
}

static void TestFree(void *Block)
{
    if (Block)
        Blocks--;
    free(Block);
}

static HBITMAP TestCreateDib(int Width, int Height, UINT32 **Bits)
{
    if (BitmapsLeft == 0)
        return NULL;
    BitmapsLeft--;
    Bitmaps++;
    *Bits = calloc((size_t)Width * Height, sizeof(UINT32));
    return *Bits;
}

static BOOL TestDeleteObject(HBITMAP Bitmap)
{
    assert(Bitmap);
    Bitmaps--;
    free(Bitmap);
    return TRUE;
}

#include "softbackdrop.h"
#include "animation_buffers.h"

static void ReferenceBlur(int *Channel, int *Scratch, int Width, int Height, int Radius)
{
    int x, y, i, Sum, Count;

    for (y = 0; y < Height; y++)
        for (x = 0; x < Width; x++)
        {
            for (Sum = Count = 0, i = -Radius; i <= Radius; i++)
                if (x + i >= 0 && x + i < Width)
                    Sum += Channel[y * Width + x + i], Count++;
            Scratch[y * Width + x] = Sum / Count;
        }
    for (y = 0; y < Height; y++)
        for (x = 0; x < Width; x++)
        {
            for (Sum = Count = 0, i = -Radius; i <= Radius; i++)
                if (y + i >= 0 && y + i < Height)
                    Sum += Scratch[(y + i) * Width + x], Count++;
            Channel[y * Width + x] = Sum / Count;
        }
}

static void Reference(const UINT32 *Source, UINT32 *Target, int Width, int Height)
{
    int SmallWidth = max(2, Width / 12), SmallHeight = max(2, Height / 12), x, y, c, Pass;
    size_t Count = (size_t)SmallWidth * SmallHeight;
    int *Channels = calloc(Count * 4, sizeof(int)), *Scratch = Channels + 3 * Count, *Plane[3];

    for (c = 0; c < 3; c++)
        Plane[c] = Channels + c * Count;
    for (y = 0; y < SmallHeight; y++)
        for (x = 0; x < SmallWidth; x++)
        {
            int Sum[3] = {0, 0, 0}, Samples = 0, sx, sy;

            for (sy = y * Height / SmallHeight; sy < (y + 1) * Height / SmallHeight; sy += 2)
                for (sx = x * Width / SmallWidth; sx < (x + 1) * Width / SmallWidth; sx += 2)
                {
                    UINT32 Pixel = Source[sy * Width + sx];

                    for (c = 0; c < 3; c++)
                        Sum[c] += (Pixel >> (16 - 8 * c)) & 0xFF;
                    Samples++;
                }
            for (c = 0; c < 3; c++)
                Plane[c][y * SmallWidth + x] = Samples ? Sum[c] / Samples : 0;
        }
    for (Pass = 0; Pass < 3; Pass++)
        for (c = 0; c < 3; c++)
            ReferenceBlur(Plane[c], Scratch, SmallWidth, SmallHeight, 2);
    for (y = 0; y < Height; y++)
    {
        float fy = ((float)y + 0.5f) * SmallHeight / Height - 0.5f;
        int y0 = max(0, min(SmallHeight - 1, (int)fy)), y1 = min(SmallHeight - 1, y0 + 1);
        float wy = max(0.0f, min(1.0f, fy - y0));

        for (x = 0; x < Width; x++)
        {
            float fx = ((float)x + 0.5f) * SmallWidth / Width - 0.5f;
            int x0 = max(0, min(SmallWidth - 1, (int)fx)), x1 = min(SmallWidth - 1, x0 + 1);
            float wx = max(0.0f, min(1.0f, fx - x0));
            UINT32 Pixel = 0;

            for (c = 0; c < 3; c++)
            {
                float Top = Plane[c][y0 * SmallWidth + x0] * (1 - wx) + Plane[c][y0 * SmallWidth + x1] * wx;
                float Bottom = Plane[c][y1 * SmallWidth + x0] * (1 - wx) + Plane[c][y1 * SmallWidth + x1] * wx;
                int Value = (int)((Top * (1 - wy) + Bottom * wy) * 0.58f);

                Pixel |= (UINT32)min(255, max(0, Value)) << (16 - 8 * c);
            }
            Target[y * Width + x] = Pixel;
        }
    }
    free(Channels);
}

static void Fill(UINT32 *Bits, int Width, int Height, int Pattern)
{
    UINT32 Seed = 12345;
    int x, y;

    for (y = 0; y < Height; y++)
        for (x = 0; x < Width; x++)
        {
            Seed = Seed * 1664525 + 1013904223;
            switch (Pattern)
            {
                case 0: Bits[y * Width + x] = ((UINT32)(x * 255 / Width) << 16) | ((UINT32)(255 - y * 255 / Height) << 8) | (UINT32)(255 - x * 255 / Width); break;
                case 1: Bits[y * Width + x] = (x ^ y) & 1 ? 0xFFFFFF : 0; break;
                case 2: Bits[y * Width + x] = Seed >> 8; break;
                case 3: Bits[y * Width + x] = x < Width / 2 ? 0xFF00FF : 0x00FF00; break;
                default: Bits[y * Width + x] = 0xFFFFFF; break;
            }
        }
}

static void TestLikeReference(int Width, int Height)
{
    size_t Count = (size_t)Width * Height, i;
    UINT32 *Source = malloc(Count * 4), *Expected = malloc(Count * 4), *Shown = malloc(Count * 4);
    SOFT_BACKDROP Soft;
    int Pattern, c;

    for (Pattern = 0; Pattern < 5; Pattern++)
    {
        Fill(Source, Width, Height, Pattern);
        Reference(Source, Expected, Width, Height);
        assert(SoftBackdropCreate(&Soft, Source, Width, Height));
        SoftBackdropDraw(&Soft, Shown, Width, Height);
        SoftBackdropFree(&Soft);
        assert(!Soft.Pixels && !Blocks);
        for (i = 0; i < Count; i++)
        {
            assert(!(Shown[i] >> 24));
            for (c = 0; c < 24; c += 8)
            {
                int Difference = (int)((Shown[i] >> c) & 0xFF) - (int)((Expected[i] >> c) & 0xFF);

                if (abs(Difference) > 1)
                {
                    printf("%dx%d pattern %d at %d,%d: %06x, expected %06x\n", Width, Height, Pattern,
                           (int)(i % Width), (int)(i / Width), Shown[i], Expected[i]);
                    abort();
                }
            }
        }
    }
    free(Source);
    free(Expected);
    free(Shown);
}

static void TestOtherSize(int Width, int Height)
{
    const UINT32 Guard = 0xDEADBEEF;
    size_t Count = (size_t)Width * Height, i;
    UINT32 *Source = malloc(1280 * 800 * 4), *Shown = malloc((Count + 64) * 4);
    SOFT_BACKDROP Soft;

    Fill(Source, 1280, 800, 4);
    assert(SoftBackdropCreate(&Soft, Source, 1280, 800));
    assert(Soft.Width == 106 && Soft.Height == 66);
    for (i = 0; i < Count + 64; i++)
        Shown[i] = Guard;
    SoftBackdropDraw(&Soft, Shown + 32, Width, Height);
    for (i = 0; i < 32; i++)
        assert(Shown[i] == Guard && Shown[Count + 32 + i] == Guard);
    for (i = 0; i < Count; i++)
        assert(Shown[32 + i] == 0x939393 || Shown[32 + i] == 0x929292);
    SoftBackdropFree(&Soft);
    free(Source);
    free(Shown);
}

static void TestNoMemory(void)
{
    UINT32 Source[13 * 7] = {0};
    SOFT_BACKDROP Soft = { 1, 1, Source };

    FailAlloc = TRUE;
    assert(!SoftBackdropCreate(&Soft, Source, 13, 7));
    assert(!Soft.Pixels);
    FailAlloc = FALSE;
}

static void TestAnimationBuffers(void)
{
    HBITMAP Layer, Before;
    UINT32 *LayerBits, *BeforeBits;
    int Left;

    for (Left = 0; Left < 2; Left++)
    {
        BitmapsLeft = Left;
        assert(!AnimationBuffers(8, 4, TRUE, &Layer, &LayerBits, &Before, &BeforeBits));
        assert(!Layer && !Before && !LayerBits && !BeforeBits && !Bitmaps);
    }
    BitmapsLeft = 2;
    assert(AnimationBuffers(8, 4, TRUE, &Layer, &LayerBits, &Before, &BeforeBits));
    assert(Layer && Before && LayerBits && BeforeBits && Bitmaps == 2);
    DeleteObject(Layer);
    DeleteObject(Before);
    BitmapsLeft = 1;
    assert(AnimationBuffers(8, 4, FALSE, &Layer, &LayerBits, &Before, &BeforeBits));
    assert(Layer && LayerBits && !Before && !BeforeBits && Bitmaps == 1);
    DeleteObject(Layer);
}

int main(void)
{
    TestLikeReference(1280, 800);
    TestLikeReference(1366, 768);
    TestLikeReference(13, 7);
    TestLikeReference(3840, 2160);
    TestOtherSize(1920, 1080);
    TestOtherSize(640, 480);
    TestOtherSize(100, 50);
    TestNoMemory();
    TestAnimationBuffers();
    assert(!Blocks && !Bitmaps);
    return 0;
}
