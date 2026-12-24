/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the clip queries and the blits of a mirrored device context
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SIZE_X 100
#define SIZE_Y 10

static void TestClip(HDC Dc, HDC Bitmap, const ULONG *Bits, const char *Name)
{
    HBRUSH Brush = CreateSolidBrush(RGB(255, 255, 255));
    RECT Rect;
    int x, Shown;

    ok(GetClipBox(Dc, &Rect) != ERROR, "%s: GetClipBox failed\n", Name);
    ok(Rect.left == 0 && Rect.top == 0 && Rect.right == SIZE_X && Rect.bottom == SIZE_Y, "%s: the whole clip box is %s\n",
       Name, wine_dbgstr_rect(&Rect));
    ok(IntersectClipRect(Dc, 10, 0, 20, SIZE_Y) != ERROR, "%s: IntersectClipRect failed\n", Name);
    ok(GetClipBox(Dc, &Rect) != ERROR, "%s: GetClipBox failed\n", Name);
    ok(Rect.left == 10 && Rect.top == 0 && Rect.right == 20 && Rect.bottom == SIZE_Y, "%s: the clip box is %s\n",
       Name, wine_dbgstr_rect(&Rect));
    for (x = 8; x < 22; x++)
    {
        SetRect(&Rect, x, 0, x + 1, SIZE_Y);
        ok(!!RectVisible(Dc, &Rect) == (x >= 10 && x < 20), "%s: RectVisible of column %d returned %d\n",
           Name, x, RectVisible(Dc, &Rect));
        PatBlt(Bitmap, 0, 0, SIZE_X, SIZE_Y, BLACKNESS);
        FillRect(Dc, &Rect, Brush);
        GdiFlush();
        for (Shown = 0; Shown < SIZE_X && !(Bits[Shown] & 0xFFFFFF); Shown++);
        ok((Shown < SIZE_X) == !!RectVisible(Dc, &Rect), "%s: column %d was %sdrawn and RectVisible returned %d\n",
           Name, x, Shown < SIZE_X ? "" : "not ", RectVisible(Dc, &Rect));
    }
    SelectClipRgn(Dc, NULL);
    DeleteObject(Brush);
}

static void TestWindow(DWORD ExStyle, const char *Name)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | ExStyle, L"Static", NULL, WS_POPUP | WS_VISIBLE,
                                  20, 30, SIZE_X, SIZE_Y, NULL, NULL, NULL, NULL);
    RECT Rect;
    HDC Dc;

    ok(Window != NULL, "%s: CreateWindowExW failed, error %lu\n", Name, GetLastError());
    if (!Window)
        return;
    Dc = GetWindowDC(Window);
    ok(GetClipBox(Dc, &Rect) != ERROR, "%s: GetClipBox failed\n", Name);
    ok(Rect.left == 0 && Rect.top == 0 && Rect.right == SIZE_X && Rect.bottom == SIZE_Y, "%s: the whole clip box is %s\n",
       Name, wine_dbgstr_rect(&Rect));
    ok(ExcludeClipRect(Dc, 0, 0, 10, SIZE_Y) != ERROR, "%s: ExcludeClipRect failed\n", Name);
    ok(GetClipBox(Dc, &Rect) != ERROR, "%s: GetClipBox failed\n", Name);
    ok(Rect.left == 10 && Rect.top == 0 && Rect.right == SIZE_X && Rect.bottom == SIZE_Y, "%s: the clip box is %s\n",
       Name, wine_dbgstr_rect(&Rect));
    ReleaseDC(Window, Dc);
    DestroyWindow(Window);
}

static void CheckContent(HDC Copy, const ULONG *Bits, int Left, int Right, BOOL FlipX, BOOL FlipY, const char *Name)
{
    HDC Screen = GetDC(NULL);
    int x, y, Wrong = 0, First = 0;

    GdiFlush();
    ok(BitBlt(Copy, 0, 0, SIZE_X, SIZE_Y, Screen, 20, 30, SRCCOPY), "%s: BitBlt failed\n", Name);
    GdiFlush();
    ReleaseDC(NULL, Screen);
    for (y = 0; y < SIZE_Y; y++)
    {
        for (x = 0; x < SIZE_X; x++)
        {
            int SourceX = FlipX ? SIZE_X - 1 - x : x, SourceY = FlipY ? SIZE_Y - 1 - y : y;
            ULONG Expected = x >= Left && x < Right ? RGB(64, SourceY * 20, SourceX * 2) : 0;

            if ((Bits[y * SIZE_X + x] & 0xFFFFFF) != Expected && !Wrong++)
                First = y * SIZE_X + x;
        }
    }
    ok(Wrong == 0, "%s: %d pixels are wrong, first at %d,%d\n", Name, Wrong, First % SIZE_X, First / SIZE_X);
}

static void TestContent(DWORD ExStyle, const char *Name)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), SIZE_X, -SIZE_Y, 1, 32, BI_RGB } };
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | ExStyle, L"Static", NULL, WS_POPUP | WS_VISIBLE,
                                  20, 30, SIZE_X, SIZE_Y, NULL, NULL, NULL, NULL);
    HDC Dc, Source = CreateCompatibleDC(NULL), Copy = CreateCompatibleDC(NULL);
    PULONG SourceBits = NULL, CopyBits = NULL;
    HBITMAP SourceBitmap = CreateDIBSection(Source, &Info, DIB_RGB_COLORS, (PVOID *)&SourceBits, NULL, 0);
    HBITMAP CopyBitmap = CreateDIBSection(Copy, &Info, DIB_RGB_COLORS, (PVOID *)&CopyBits, NULL, 0);
    HGDIOBJ OldSource = SelectObject(Source, SourceBitmap), OldCopy = SelectObject(Copy, CopyBitmap);
    BOOL Mirrored = (ExStyle & WS_EX_LAYOUTRTL) != 0;
    char Case[80];
    int i;

    ok(Window && SourceBits && CopyBits, "%s: the test could not be set up\n", Name);
    if (Window && SourceBits && CopyBits)
    {
        for (i = 0; i < SIZE_X * SIZE_Y; i++)
            SourceBits[i] = RGB(64, i / SIZE_X * 20, i % SIZE_X * 2);
        UpdateWindow(Window);
        Dc = GetWindowDC(Window);
        for (i = 0; i < 8; i++)
        {
            BOOL FlipX = i & 1, FlipY = (i & 2) != 0, Clip = (i & 4) != 0;
            int Left = Clip ? 30 : 0, Right = Clip ? 45 : SIZE_X;

            /* INFO_NEEDED: which pixels a negative width covers in a mirrored window on Windows 11 */
            if (Mirrored && FlipX)
                continue;
            sprintf(Case, "%s%s%s%s", Name, FlipX ? ", negative width" : "", FlipY ? ", negative height" : "",
                    Clip ? ", clipped" : "");
            PatBlt(Dc, 0, 0, SIZE_X, SIZE_Y, BLACKNESS);
            if (Clip)
                IntersectClipRect(Dc, Left, 0, Right, SIZE_Y);
            if (FlipX || FlipY)
            {
                ok(StretchBlt(Dc, FlipX ? SIZE_X - 1 : 0, FlipY ? SIZE_Y - 1 : 0, FlipX ? -SIZE_X : SIZE_X,
                              FlipY ? -SIZE_Y : SIZE_Y, Source, 0, 0, SIZE_X, SIZE_Y, SRCCOPY),
                   "%s: StretchBlt failed\n", Case);
            }
            else
            {
                ok(BitBlt(Dc, 0, 0, SIZE_X, SIZE_Y, Source, 0, 0, SRCCOPY), "%s: BitBlt failed\n", Case);
            }
            SelectClipRgn(Dc, NULL);
            CheckContent(Copy, CopyBits, Mirrored ? SIZE_X - Right : Left, Mirrored ? SIZE_X - Left : Right,
                         FlipX != Mirrored, FlipY, Case);
        }
        ReleaseDC(Window, Dc);
    }
    SelectObject(Source, OldSource);
    SelectObject(Copy, OldCopy);
    DeleteObject(SourceBitmap);
    DeleteObject(CopyBitmap);
    DeleteDC(Source);
    DeleteDC(Copy);
    if (Window)
        DestroyWindow(Window);
}

START_TEST(MirroredClip)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), SIZE_X, -SIZE_Y, 1, 32, BI_RGB } };
    PVOID Bits = NULL;
    HDC Dc = CreateCompatibleDC(NULL), Compatible;
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Dc, Bitmap);

    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    if (!Bitmap)
        return;
    TestClip(Dc, Dc, Bits, "left to right");
    SetLayout(Dc, LAYOUT_RTL);
    TestClip(Dc, Dc, Bits, "right to left");

    Compatible = CreateCompatibleDC(Dc);
    trace("The layout of a DC compatible with a mirrored one is %lx\n", GetLayout(Compatible));
    SelectObject(Dc, Old);
    Old = SelectObject(Compatible, Bitmap);
    TestClip(Compatible, Compatible, Bits, "compatible with right to left");
    SelectObject(Compatible, Old);
    DeleteDC(Compatible);
    DeleteDC(Dc);
    DeleteObject(Bitmap);

    TestWindow(0, "window");
    TestWindow(WS_EX_LAYOUTRTL, "mirrored window");
    TestContent(0, "blit to a window");
    TestContent(WS_EX_LAYOUTRTL, "blit to a mirrored window");
}
