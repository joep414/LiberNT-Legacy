/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that BitBlt takes negative logical coordinates to the exact pixel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CX 256

static HBITMAP
CreateRow(HDC hdc, PDWORD *Bits)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), CX, -1, 1, 32, BI_RGB } };

    return CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (PVOID *)Bits, NULL, 0);
}

START_TEST(BitBltNegative)
{
    HDC hdcSrc = CreateCompatibleDC(NULL), hdcDst = CreateCompatibleDC(NULL);
    PDWORD Src, Dst;
    HBITMAP hbmSrc = CreateRow(hdcSrc, &Src), hbmDst = CreateRow(hdcDst, &Dst);
    HGDIOBJ hbmOldSrc = SelectObject(hdcSrc, hbmSrc), hbmOldDst = SelectObject(hdcDst, hbmDst);
    int x;

    for (x = 0; x < CX; x++)
        Src[x] = x + 1;

    for (x = 1; x < CX; x++)
    {
        ZeroMemory(Dst, CX * sizeof(*Dst));
        ok(BitBlt(hdcDst, 0, 0, CX, 1, hdcSrc, -x, 0, SRCCOPY), "BitBlt from %d failed\n", -x);
        GdiFlush();
        ok(Dst[x] == 1, "source %d puts pixel %ld at %d\n", -x, (LONG)Dst[x] - 1, x);

        ZeroMemory(Dst, CX * sizeof(*Dst));
        ok(BitBlt(hdcDst, -x, 0, CX, 1, hdcSrc, 0, 0, SRCCOPY), "BitBlt to %d failed\n", -x);
        GdiFlush();
        ok(Dst[0] == (DWORD)x + 1, "destination %d puts pixel %ld at 0\n", -x, (LONG)Dst[0] - 1);
    }

    SelectObject(hdcSrc, hbmOldSrc);
    SelectObject(hdcDst, hbmOldDst);
    DeleteObject(hbmSrc);
    DeleteObject(hbmDst);
    DeleteDC(hdcSrc);
    DeleteDC(hdcDst);
}
