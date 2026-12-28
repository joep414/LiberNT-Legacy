/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a picture scaled on the screen looks like one scaled in memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>

#define WIDTH 400
#define HEIGHT 300
#define DRAWS 4

static HWND Window;
static HDC Screen, Kept, Memory;
static ARGB *KeptBits, *MemoryBits;

static HDC MakeDib(ARGB **Bits)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB}};
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)Bits, NULL, 0);

    ok(Dc != NULL && Bitmap != NULL, "no memory bitmap\n");
    SelectObject(Dc, Bitmap);
    return Dc;
}

static GpBitmap *MakePicture(INT Width, INT Height, PixelFormat Format)
{
    GpBitmap *Bitmap = NULL;
    BitmapData Data;
    INT x, y;

    ok_int(GdipCreateBitmapFromScan0(Width, Height, 0, Format, NULL, &Bitmap), Ok);
    ok_int(GdipBitmapLockBits(Bitmap, NULL, ImageLockModeWrite, PixelFormat32bppARGB, &Data), Ok);
    for (y = 0; y < Height; y++)
        for (x = 0; x < Width; x++)
            ((ARGB *)((BYTE *)Data.Scan0 + y * Data.Stride))[x] = (64 + 191 * x / Width) << 24 | (255 * x / Width) << 16 |
                                                                 (255 * y / Height) << 8 | (255 - 255 * x / Width);
    ok_int(GdipBitmapUnlockBits(Bitmap, &Data), Ok);
    return Bitmap;
}

struct Case
{
    const char *Name;
    INT Width, Height;
    PixelFormat Format;
    PixelOffsetMode Offset;
    CompositingMode Compositing;
    RECT Source, Target, Clip;
};

static void Draw(HDC Dc, GpBitmap *Picture, const struct Case *Case)
{
    const RECT *From = &Case->Source, *To = &Case->Target;
    GpGraphics *Graphics = NULL;

    PatBlt(Dc, 0, 0, WIDTH, HEIGHT, WHITENESS);
    ok_int(GdipCreateFromHDC(Dc, &Graphics), Ok);
    ok_int(GdipSetPixelOffsetMode(Graphics, Case->Offset), Ok);
    ok_int(GdipSetCompositingMode(Graphics, Case->Compositing), Ok);
    if (!IsRectEmpty(&Case->Clip))
        ok_int(GdipSetClipRectI(Graphics, Case->Clip.left, Case->Clip.top, Case->Clip.right - Case->Clip.left,
                                Case->Clip.bottom - Case->Clip.top, CombineModeReplace), Ok);
    ok_int(GdipDrawImageRectRectI(Graphics, (GpImage *)Picture, To->left, To->top, To->right - To->left, To->bottom - To->top,
                                  From->left, From->top, From->right - From->left, From->bottom - From->top,
                                  UnitPixel, NULL, NULL, NULL), Ok);
    GdipDeleteGraphics(Graphics);
    GdiFlush();
}

static void Compare(const char *Name, const char *Where, INT Tolerance)
{
    INT x, y, Shift, Difference, Largest = 0, LargestX = 0, LargestY = 0;

    for (y = 0; y < HEIGHT; y++)
        for (x = 0; x < WIDTH; x++)
            for (Shift = 0; Shift < 24; Shift += 8)
            {
                Difference = abs((INT)((KeptBits[y * WIDTH + x] >> Shift) & 0xFF) - (INT)((MemoryBits[y * WIDTH + x] >> Shift) & 0xFF));
                if (Difference > Largest)
                {
                    Largest = Difference;
                    LargestX = x;
                    LargestY = y;
                }
            }
    ok(Largest <= Tolerance, "%s, %s: pixel %d,%d is off by %d\n", Name, Where, LargestX, LargestY, Largest);
}

static void Test_Case(const struct Case *Case)
{
    INT Tolerance = GetDeviceCaps(Screen, BITSPIXEL) <= 16 ? 20 : 8;
    HDC Compatible = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, WIDTH, HEIGHT);
    HGDIOBJ Old = SelectObject(Compatible, Bitmap);
    GpBitmap *Picture = MakePicture(Case->Width, Case->Height, Case->Format);
    INT i;

    Draw(Memory, Picture, Case);
    for (i = 0; i < DRAWS; i++)
    {
        Draw(Screen, Picture, Case);
        BitBlt(Kept, 0, 0, WIDTH, HEIGHT, Screen, 0, 0, SRCCOPY);
        GdiFlush();
        Compare(Case->Name, "window", Tolerance);

        Draw(Compatible, Picture, Case);
        BitBlt(Kept, 0, 0, WIDTH, HEIGHT, Compatible, 0, 0, SRCCOPY);
        GdiFlush();
        Compare(Case->Name, "compatible bitmap", Tolerance);
    }

    GdipDisposeImage((GpImage *)Picture);
    SelectObject(Compatible, Old);
    DeleteObject(Bitmap);
    DeleteDC(Compatible);
}

START_TEST(ScaleOnScreen)
{
#define OPAQUE_FORMAT PixelFormat24bppRGB
#define ALPHA_FORMAT PixelFormat32bppARGB
#define OVER CompositingModeSourceOver
#define COPY CompositingModeSourceCopy
    static const struct Case Cases[] =
    {
        {"enlarged", 100, 75, OPAQUE_FORMAT, PixelOffsetModeDefault, OVER, {0, 0, 100, 75}, {0, 0, 400, 300}},
        {"enlarged, transparent", 100, 75, ALPHA_FORMAT, PixelOffsetModeDefault, OVER, {0, 0, 100, 75}, {0, 0, 400, 300}},
        {"enlarged, premultiplied", 100, 75, PixelFormat32bppPARGB, PixelOffsetModeDefault, OVER, {0, 0, 100, 75}, {0, 0, 400, 300}},
        {"half pixel offset", 100, 75, OPAQUE_FORMAT, PixelOffsetModeHalf, OVER, {0, 0, 100, 75}, {0, 0, 400, 300}},
        {"half pixel offset, transparent", 100, 75, ALPHA_FORMAT, PixelOffsetModeHalf, OVER, {0, 0, 100, 75}, {0, 0, 400, 300}},
        {"slightly enlarged", 300, 200, OPAQUE_FORMAT, PixelOffsetModeDefault, OVER, {0, 0, 300, 200}, {0, 0, 400, 300}},
        {"reduced", 800, 600, OPAQUE_FORMAT, PixelOffsetModeDefault, OVER, {0, 0, 800, 600}, {0, 0, 400, 300}},
        {"reduced, transparent", 800, 600, ALPHA_FORMAT, PixelOffsetModeDefault, OVER, {0, 0, 800, 600}, {0, 0, 400, 300}},
        {"wider and lower", 100, 400, OPAQUE_FORMAT, PixelOffsetModeDefault, OVER, {0, 0, 100, 400}, {0, 0, 400, 300}},
        {"a part of the picture", 200, 150, OPAQUE_FORMAT, PixelOffsetModeDefault, OVER, {50, 30, 150, 105}, {0, 0, 400, 300}},
        {"beside the corner", 100, 75, ALPHA_FORMAT, PixelOffsetModeDefault, OVER, {0, 0, 100, 75}, {40, 30, 340, 255}},
        {"over the edges", 100, 75, OPAQUE_FORMAT, PixelOffsetModeDefault, OVER, {0, 0, 100, 75}, {-60, -40, 540, 410}},
        {"clipped", 100, 75, ALPHA_FORMAT, PixelOffsetModeDefault, OVER, {0, 0, 100, 75}, {0, 0, 400, 300}, {37, 41, 311, 222}},
        {"replacing", 100, 75, OPAQUE_FORMAT, PixelOffsetModeDefault, COPY, {0, 0, 100, 75}, {40, 30, 340, 255}},
        {"replacing, transparent", 100, 75, ALPHA_FORMAT, PixelOffsetModeHalf, COPY, {0, 0, 100, 75}, {0, 0, 400, 300}},
        {"a few pixels", 3, 3, OPAQUE_FORMAT, PixelOffsetModeDefault, OVER, {0, 0, 3, 3}, {0, 0, 400, 300}},
    };
    struct GdiplusStartupInput Input = {1};
    ULONG_PTR Token;
    UINT i;

    ok_int(GdiplusStartup(&Token, &Input, NULL), Ok);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"Static", NULL, WS_POPUP | WS_VISIBLE, 60, 60, WIDTH, HEIGHT,
                             NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    UpdateWindow(Window);
    Screen = GetDC(Window);
    Kept = MakeDib(&KeptBits);
    Memory = MakeDib(&MemoryBits);

    for (i = 0; i < ARRAYSIZE(Cases); i++)
        Test_Case(&Cases[i]);

    ReleaseDC(Window, Screen);
    DestroyWindow(Window);
    GdiplusShutdown(Token);
}
