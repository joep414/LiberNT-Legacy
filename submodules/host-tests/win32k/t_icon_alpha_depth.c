/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An icon made from bitmaps, and a copy of it, keep their alpha at every color depth of the screen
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

#define TRACE(...)
#define ERR(...)
#define WARN(...)
#include "icon_alpha_types.h"
#include "icon_alpha_code.h"

#define SIZE_SMALL 4
#define SIZE_LARGE 8
#define MAX_BITMAPS 16
#define SCREEN_DC ((HDC)0x1000)

typedef struct _FAKE_BITMAP
{
    BOOL Used, DibSection, OfDevice;
    INT Width, Height, Depth;
    DWORD Pixels[SIZE_LARGE * SIZE_LARGE];
} FAKE_BITMAP;

typedef struct _FAKE_DC
{
    BOOL Used;
    FAKE_BITMAP *Selected;
} FAKE_DC;

static FAKE_BITMAP Bitmaps[MAX_BITMAPS], Stock;
static FAKE_DC MemoryDcs[4];
static INT ScreenDepth;
static LONG ScreenDcs, Allocations;

static FAKE_BITMAP *NewBitmap(INT Width, INT Height, INT Depth)
{
    ULONG i;

    for (i = 0; i < MAX_BITMAPS && Bitmaps[i].Used; i++)
        ;
    HOST_CHECK(i < MAX_BITMAPS && Width <= SIZE_LARGE && Height <= SIZE_LARGE);
    RtlZeroMemory(&Bitmaps[i], sizeof(Bitmaps[i]));
    Bitmaps[i].Used = TRUE;
    Bitmaps[i].Width = Width;
    Bitmaps[i].Height = Height;
    Bitmaps[i].Depth = Depth;
    return &Bitmaps[i];
}

/* Only 32 bits per pixel hold alpha */
static DWORD Store(INT Depth, DWORD Pixel)
{
    if (Depth == 32)
        return Pixel;
    if (Depth == 16)
        return Pixel & 0xf8f8f8;
    return Pixel & 0xffffff;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    Allocations++;
    return calloc(1, Size);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    if (Memory != NULL)
        Allocations--;
    free(Memory);
    return TRUE;
}

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
VOID WINAPI SetLastError(DWORD Error) { }

HDC WINAPI CreateDCW(LPCWSTR Driver, LPCWSTR Device, LPCWSTR Port, const DEVMODEW *Mode)
{
    ScreenDcs++;
    return SCREEN_DC;
}

HDC WINAPI CreateCompatibleDC(HDC Dc)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(MemoryDcs) && MemoryDcs[i].Used; i++)
        ;
    HOST_CHECK(i < RTL_NUMBER_OF(MemoryDcs));
    MemoryDcs[i].Used = TRUE;
    MemoryDcs[i].Selected = &Stock;
    return (HDC)&MemoryDcs[i];
}

BOOL WINAPI DeleteDC(HDC Dc)
{
    if (Dc == SCREEN_DC)
        ScreenDcs--;
    else
        ((FAKE_DC *)Dc)->Used = FALSE;
    return TRUE;
}

INT WINAPI GetDeviceCaps(HDC Dc, INT Index)
{
    HOST_CHECK(Index == BITSPIXEL || Index == PLANES);
    return Index == BITSPIXEL ? ScreenDepth : 1;
}

/* A device-dependent bitmap goes into a DC of its own device, of its depth, or not at all, and is read back by the same rule */
static BOOL Selectable(const FAKE_BITMAP *Bitmap)
{
    return Bitmap == &Stock || Bitmap->DibSection || Bitmap->OfDevice || Bitmap->Depth == 1 ||
           Bitmap->Depth == ScreenDepth;
}

HGDIOBJ WINAPI SelectObject(HDC Dc, HGDIOBJ Object)
{
    FAKE_DC *Memory = (FAKE_DC *)Dc;
    FAKE_BITMAP *Bitmap = (FAKE_BITMAP *)Object, *Old = Memory->Selected;

    HOST_CHECK(Dc != SCREEN_DC);
    if (!Selectable(Bitmap))
        return NULL;
    Memory->Selected = Bitmap;
    return (HGDIOBJ)Old;
}

BOOL WINAPI DeleteObject(HGDIOBJ Object)
{
    ((FAKE_BITMAP *)Object)->Used = FALSE;
    return TRUE;
}

INT WINAPI GetObjectW(HGDIOBJ Object, INT Size, LPVOID Data)
{
    FAKE_BITMAP *Bitmap = (FAKE_BITMAP *)Object;
    BITMAP *Info = Data;

    HOST_CHECK(Size == sizeof(BITMAP));
    RtlZeroMemory(Info, sizeof(*Info));
    Info->bmWidth = Bitmap->Width;
    Info->bmHeight = Bitmap->Height;
    Info->bmPlanes = 1;
    Info->bmBitsPixel = Bitmap->Depth;
    return sizeof(BITMAP);
}

INT WINAPI GetObjectA(HGDIOBJ Object, INT Size, LPVOID Data) { return GetObjectW(Object, Size, Data); }

HBITMAP WINAPI CreateCompatibleBitmap(HDC Dc, INT Width, INT Height)
{
    FAKE_BITMAP *Bitmap = NewBitmap(Width, Height, ScreenDepth);

    HOST_CHECK(Dc == SCREEN_DC);
    Bitmap->OfDevice = TRUE;
    return (HBITMAP)Bitmap;
}

static DWORD *Row(PVOID Bits, const BITMAPINFO *Info, INT y)
{
    INT Height = abs(Info->bmiHeader.biHeight);

    return (DWORD *)Bits + (Info->bmiHeader.biHeight < 0 ? y : Height - 1 - y) * Info->bmiHeader.biWidth;
}

INT WINAPI GetDIBits(HDC Dc, HBITMAP Handle, UINT Start, UINT Lines, LPVOID Bits, LPBITMAPINFO Info, UINT Usage)
{
    FAKE_BITMAP *Bitmap = (FAKE_BITMAP *)Handle;
    INT x, y, Depth = Info->bmiHeader.biBitCount;

    HOST_CHECK(Bits != NULL && Start == 0 && Info->bmiHeader.biWidth == Bitmap->Width && Lines == (UINT)Bitmap->Height);
    HOST_CHECK(Depth == 32 || Depth == 16);
    if (!Selectable(Bitmap))
        return 0;
    for (y = 0; y < Bitmap->Height; y++)
    {
        for (x = 0; x < Bitmap->Width; x++)
        {
            if (Depth == 32)
                Row(Bits, Info, y)[x] = Bitmap->Pixels[y * Bitmap->Width + x];
            else
                ((WORD *)Bits)[(Bitmap->Height - 1 - y) * Bitmap->Width + x] = (WORD)Bitmap->Pixels[y * Bitmap->Width + x];
        }
    }
    return Lines;
}

HBITMAP WINAPI CreateDIBitmap(HDC Dc, const BITMAPINFOHEADER *Header, DWORD Init, LPCVOID Bits, const BITMAPINFO *Info, UINT Usage)
{
    FAKE_BITMAP *Bitmap;
    INT x, y;

    HOST_CHECK((Init & 2) && Info->bmiHeader.biBitCount == 32);
    Bitmap = NewBitmap(Info->bmiHeader.biWidth, abs(Info->bmiHeader.biHeight), 32);
    Bitmap->OfDevice = TRUE;
    for (y = 0; (Init & CBM_INIT) && y < Bitmap->Height; y++)
        for (x = 0; x < Bitmap->Width; x++)
            Bitmap->Pixels[y * Bitmap->Width + x] = Row((PVOID)Bits, Info, y)[x];
    return (HBITMAP)Bitmap;
}

BOOL WINAPI StretchBlt(HDC To, INT xTo, INT yTo, INT cxTo, INT cyTo, HDC From, INT xFrom, INT yFrom, INT cxFrom, INT cyFrom, DWORD Rop)
{
    FAKE_BITMAP *Target = ((FAKE_DC *)To)->Selected, *Source = ((FAKE_DC *)From)->Selected;
    INT x, y;

    HOST_CHECK(Rop == SRCCOPY && xTo == 0 && yTo == 0 && xFrom == 0 && yFrom == 0);
    for (y = 0; y < cyTo; y++)
        for (x = 0; x < cxTo; x++)
            Target->Pixels[y * Target->Width + x] =
                Store(Target->Depth, Source->Pixels[(y * cyFrom / cyTo) * Source->Width + x * cxFrom / cxTo]);
    return TRUE;
}

INT WINAPI StretchDIBits(HDC To, INT xTo, INT yTo, INT cxTo, INT cyTo, INT xFrom, INT yFrom, INT cxFrom, INT cyFrom,
                         const VOID *Bits, const BITMAPINFO *Info, UINT Usage, DWORD Rop)
{
    FAKE_BITMAP *Target = ((FAKE_DC *)To)->Selected;
    INT x, y;

    HOST_CHECK(cxTo == cxFrom && cyTo == cyFrom);
    for (y = 0; y < cyTo; y++)
    {
        for (x = 0; x < cxTo; x++)
        {
            DWORD Pixel = Info->bmiHeader.biBitCount == 32 ? Row((PVOID)Bits, Info, y)[x]
                                                           : ((const WORD *)Bits)[(cyFrom - 1 - y) * cxFrom + x];

            Target->Pixels[y * Target->Width + x] = Store(Target->Depth, Pixel);
        }
    }
    return cyTo;
}

HANDLE WINAPI CopyImage(HANDLE Image, UINT Type, INT Width, INT Height, UINT Flags)
{
    FAKE_BITMAP *From = (FAKE_BITMAP *)Image;

    HOST_CHECK(Type == IMAGE_BITMAP && Flags == LR_MONOCHROME && From->Depth == 1);
    return NewBitmap(From->Width, From->Height, 1);
}

static const DWORD Glyph[4] = { 0x00000000, 0xff204060, 0x80ff8000, 0x01ffffff };

static DWORD Premultiplied(DWORD Pixel)
{
    DWORD Alpha = Pixel >> 24;

    return (Alpha << 24) | (((Pixel >> 16 & 0xff) * Alpha / 255) << 16) | (((Pixel >> 8 & 0xff) * Alpha / 255) << 8) |
           ((Pixel & 0xff) * Alpha / 255);
}

static FAKE_BITMAP *Source(INT Size, INT Depth, BOOL Alpha)
{
    FAKE_BITMAP *Bitmap = NewBitmap(Size, Size, Depth);
    INT i;

    for (i = 0; i < Size * Size; i++)
        Bitmap->Pixels[i] = Store(Depth, Alpha ? Glyph[(i % Size + i / Size) * SIZE_SMALL / Size % 4] : 0x204060);
    return Bitmap;
}

static VOID Check(const char *Case, const CURSORDATA *Data, const FAKE_BITMAP *From, BOOL Alpha)
{
    FAKE_BITMAP *Color = (FAKE_BITMAP *)Data->hbmColor, *Blend = (FAKE_BITMAP *)Data->hbmAlpha;
    INT x, y, Scale = From->Width / SIZE_SMALL, Bad = 0;

    HOST_CHECK_MSG(Color->Depth == (Alpha ? 32 : ScreenDepth) && Data->bpp == Color->Depth, "%s, %d bpp screen: %d bpp colors, %d recorded",
                   Case, ScreenDepth, Color->Depth, (int)Data->bpp);
    HOST_CHECK_MSG((Blend != NULL) == Alpha, "%s, %d bpp screen: alpha bitmap %p", Case, ScreenDepth, Blend);
    for (y = 0; y < SIZE_SMALL; y++)
    {
        for (x = 0; x < SIZE_SMALL; x++)
        {
            DWORD Pixel = From->Pixels[y * Scale * From->Width + x * Scale];

            Bad += Color->Pixels[y * SIZE_SMALL + x] != Store(Color->Depth, Pixel);
            if (Blend != NULL)
                Bad += Blend->Pixels[y * SIZE_SMALL + x] != Premultiplied(Pixel);
        }
    }
    HOST_CHECK_MSG(Bad == 0, "%s, %d bpp screen: %d wrong pixels", Case, ScreenDepth, Bad);
}

/* What GetIconInfo gives: a bitmap of the same device */
static HBITMAP Copy(HBITMAP Handle)
{
    FAKE_BITMAP *From = (FAKE_BITMAP *)Handle, *To = NewBitmap(From->Width, From->Height, From->Depth);

    To->OfDevice = From->OfDevice;
    RtlCopyMemory(To->Pixels, From->Pixels, sizeof(To->Pixels));
    return (HBITMAP)To;
}

static VOID FreeData(CURSORDATA *Data)
{
    DeleteObject(Data->hbmColor);
    if (Data->hbmMask != NULL)
        DeleteObject(Data->hbmMask);
    if (Data->hbmAlpha != NULL)
        DeleteObject(Data->hbmAlpha);
}

static VOID Run(const char *Case, INT Size, INT Depth, BOOL DibSection, BOOL Alpha)
{
    CURSORDATA Data, Again;
    ICONINFO Info = { TRUE };
    FAKE_BITMAP *From = Source(Size, Depth, Alpha);
    ULONG i, Left = 0;

    From->DibSection = DibSection;
    Info.hbmColor = (HBITMAP)From;
    Info.hbmMask = (HBITMAP)NewBitmap(SIZE_SMALL, SIZE_SMALL, 1);
    HOST_CHECK(CURSORICON_GetCursorDataFromIconInfo(&Data, &Info));
    Check(Case, &Data, From, Alpha);

    Info.hbmColor = Copy(Data.hbmColor);
    HOST_CHECK(CURSORICON_GetCursorDataFromIconInfo(&Again, &Info));
    Check(Case, &Again, (FAKE_BITMAP *)Info.hbmColor, Alpha);

    DeleteObject(Info.hbmColor);
    DeleteObject(Info.hbmMask);
    DeleteObject((HBITMAP)From);
    FreeData(&Data);
    FreeData(&Again);
    for (i = 0; i < MAX_BITMAPS; i++)
        Left += Bitmaps[i].Used;
    HOST_CHECK_MSG(Left == 0 && ScreenDcs == 0 && Allocations == 0, "%s: %u bitmaps, %d screen DCs, %d allocations left", Case,
                   (unsigned)Left, (int)ScreenDcs, (int)Allocations);
    for (i = 0; i < RTL_NUMBER_OF(MemoryDcs); i++)
        HOST_CHECK(!MemoryDcs[i].Used);
}

int main(void)
{
    static const INT Depths[] = { 32, 16 };
    ULONG i;

    Stock.Used = TRUE;
    for (i = 0; i < RTL_NUMBER_OF(Depths); i++)
    {
        ScreenDepth = Depths[i];
        Run("a DIB section with alpha", SIZE_SMALL, 32, TRUE, TRUE);
        Run("a larger DIB section with alpha", SIZE_LARGE, 32, TRUE, TRUE);
        if (ScreenDepth == 32)
            Run("a 32 bpp bitmap with alpha", SIZE_SMALL, 32, FALSE, TRUE);
        Run("a DIB section without alpha", SIZE_SMALL, 32, TRUE, FALSE);
        Run("a bitmap of the screen's depth", SIZE_SMALL, ScreenDepth, FALSE, FALSE);
    }
    return HOST_CHECK_DONE();
}
