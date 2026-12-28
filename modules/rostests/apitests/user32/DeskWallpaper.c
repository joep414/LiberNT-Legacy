/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for SPI_SETDESKWALLPAPER and the transcoded wallpaper cache
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <winreg.h>
#include <winnls.h>
#include <objbase.h>
#include <gdiplus.h>

static const WCHAR DesktopKey[] = L"Control Panel\\Desktop";

static
BOOL
SaveImage(
    _In_ GpBitmap* Bitmap,
    _In_ PCWSTR MimeType,
    _In_ PCWSTR Path)
{
    ImageCodecInfo* Codecs;
    UINT Count = 0, Size = 0, Index;
    BOOL Saved = FALSE;

    if (GdipGetImageEncodersSize(&Count, &Size) != Ok || Size == 0)
        return FALSE;
    Codecs = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Codecs)
        return FALSE;
    if (GdipGetImageEncoders(Count, Size, Codecs) == Ok)
    {
        for (Index = 0; Index < Count; Index++)
        {
            if (lstrcmpiW(Codecs[Index].MimeType, MimeType) == 0)
            {
                Saved = GdipSaveImageToFile((GpImage*)Bitmap, Path, &Codecs[Index].Clsid, NULL) == Ok;
                break;
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, Codecs);
    return Saved;
}

static
BOOL
CreateImages(
    _In_ PCWSTR Png,
    _In_ PCWSTR Jpg,
    _In_ PCWSTR Bmp)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR Token;
    GpBitmap* Bitmap = NULL;
    GpGraphics* Graphics = NULL;
    BOOL Result = FALSE;

    if (GdiplusStartup(&Token, &Input, NULL) != Ok)
        return FALSE;
    if (GdipCreateBitmapFromScan0(64, 48, 0, PixelFormat32bppRGB, NULL, &Bitmap) == Ok &&
        GdipGetImageGraphicsContext((GpImage*)Bitmap, &Graphics) == Ok)
    {
        GdipGraphicsClear(Graphics, 0xFFFF0000);
        GdipDeleteGraphics(Graphics);
        Result = SaveImage(Bitmap, L"image/png", Png) &&
                 SaveImage(Bitmap, L"image/jpeg", Jpg) &&
                 SaveImage(Bitmap, L"image/bmp", Bmp);
    }
    if (Bitmap)
        GdipDisposeImage((GpImage*)Bitmap);
    GdiplusShutdown(Token);
    return Result;
}

static
DWORD
ReadHead(
    _In_ PCWSTR Path,
    _Out_ PDWORD FileSize)
{
    HANDLE File;
    DWORD Head = 0, Read = 0;

    *FileSize = 0;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return 0;
    *FileSize = GetFileSize(File, NULL);
    if (!ReadFile(File, &Head, sizeof(Head), &Read, NULL) || Read != sizeof(Head))
        Head = 0;
    CloseHandle(File);
    return Head;
}

static
DWORD
QueryTranscodedCount(VOID)
{
    DWORD Count = 0, Size = sizeof(Count), Type = 0;

    if (RegGetValueW(HKEY_CURRENT_USER, DesktopKey, L"TranscodedImageCount", RRF_RT_REG_DWORD, &Type, &Count, &Size) != ERROR_SUCCESS)
        Count = 0;
    return Count;
}

static
VOID
CheckWallpaper(
    _In_ PCWSTR Path,
    _In_ PCWSTR Transcoded,
    _In_ DWORD ExpectedHead,
    _In_ DWORD ExpectedMask,
    _In_ int Line)
{
    WCHAR Current[MAX_PATH + 1], Stored[MAX_PATH + 1];
    DWORD Size = sizeof(Stored), Head, FileSize, SourceSize;
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)Path, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    ok_(__FILE__, Line)(Ret, "SPI_SETDESKWALLPAPER(%S) failed, error %lu\n", Path, GetLastError());

    Current[0] = UNICODE_NULL;
    Ret = SystemParametersInfoW(SPI_GETDESKWALLPAPER, ARRAYSIZE(Current), Current, 0);
    ok_(__FILE__, Line)(Ret, "SPI_GETDESKWALLPAPER failed, error %lu\n", GetLastError());
    ok_(__FILE__, Line)(lstrcmpiW(Current, Path) == 0, "SPI_GETDESKWALLPAPER returned %S, expected %S\n", Current, Path);

    Stored[0] = UNICODE_NULL;
    RegGetValueW(HKEY_CURRENT_USER, DesktopKey, L"Wallpaper", RRF_RT_REG_SZ, NULL, Stored, &Size);
    ok_(__FILE__, Line)(lstrcmpiW(Stored, Path) == 0, "Wallpaper value is %S, expected %S\n", Stored, Path);

    Head = ReadHead(Transcoded, &FileSize);
    ok_(__FILE__, Line)((Head & ExpectedMask) == ExpectedHead, "TranscodedWallpaper starts with 0x%08lx, expected 0x%08lx\n", Head, ExpectedHead);
    ReadHead(Path, &SourceSize);
    printf("%S: transcoded size %lu, source size %lu\n", Path, FileSize, SourceSize);
}

static
VOID
CheckGetW(
    _In_ PCWSTR Path,
    _In_ UINT Size,
    _In_ int Line)
{
    WCHAR Buffer[MAX_PATH + 8];
    UINT Length = lstrlenW(Path), Copied, Index;
    BOOL Ret;

    for (Index = 0; Index < ARRAYSIZE(Buffer); Index++)
        Buffer[Index] = 0xCCCC;
    SetLastError(0xdeadbeef);
    Ret = SystemParametersInfoW(SPI_GETDESKWALLPAPER, Size, Buffer, 0);
    ok_(__FILE__, Line)(GetLastError() == 0xdeadbeef, "size %u: error %lu\n", Size, GetLastError());
    if (!Size)
    {
        ok_(__FILE__, Line)(!Ret, "size 0 succeeded\n");
        ok_(__FILE__, Line)(Buffer[0] == 0xCCCC, "size 0 wrote 0x%04x\n", Buffer[0]);
        return;
    }
    ok_(__FILE__, Line)(Ret, "size %u failed\n", Size);
    Copied = min(Length, Size - 1);
    ok_(__FILE__, Line)(!memcmp(Buffer, Path, Copied * sizeof(WCHAR)), "size %u: the first %u characters differ from %S\n",
                        Size, Copied, Path);
    for (Index = Copied; Index < Size; Index++)
        if (Buffer[Index]) break;
    ok_(__FILE__, Line)(Index == Size, "size %u: 0x%04x at %u, expected zeros from %u\n", Size,
                        Index < Size ? Buffer[Index] : 0, Index, Copied);
    ok_(__FILE__, Line)(Buffer[Size] == 0xCCCC, "size %u: wrote 0x%04x past the buffer\n", Size, Buffer[Size]);
}

static
VOID
CheckGetA(
    _In_ PCSTR Path,
    _In_ UINT Size,
    _In_ int Line)
{
    CHAR Buffer[MAX_PATH + 8];
    UINT Length = lstrlenA(Path), Copied;
    BOOL Ret;

    memset(Buffer, 0xCC, sizeof(Buffer));
    SetLastError(0xdeadbeef);
    Ret = SystemParametersInfoA(SPI_GETDESKWALLPAPER, Size, Buffer, 0);
    ok_(__FILE__, Line)(GetLastError() == 0xdeadbeef, "size %u: error %lu\n", Size, GetLastError());
    if (!Size)
    {
        ok_(__FILE__, Line)(!Ret, "size 0 succeeded\n");
        ok_(__FILE__, Line)((BYTE)Buffer[0] == 0xCC, "size 0 wrote 0x%02x\n", (BYTE)Buffer[0]);
        return;
    }
    ok_(__FILE__, Line)(Ret, "size %u failed\n", Size);
    Copied = min(Length, Size - 1);
    ok_(__FILE__, Line)(!memcmp(Buffer, Path, Copied) && !Buffer[Copied], "size %u: '%.*s', expected '%.*s'\n",
                        Size, (int)Copied, Buffer, (int)Copied, Path);
}

static
VOID
TestGetBuffer(
    _In_ PCWSTR Path)
{
    static const UINT Sizes[] = { MAX_PATH, 1, 2, 4, 0 };
    CHAR PathA[MAX_PATH];
    UINT Index;

    WideCharToMultiByte(CP_ACP, 0, Path, -1, PathA, ARRAYSIZE(PathA), NULL, NULL);
    ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)Path, 0), "SPI_SETDESKWALLPAPER(%S) failed\n", Path);
    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
    {
        CheckGetW(Path, Sizes[Index], __LINE__);
        CheckGetA(PathA, Sizes[Index], __LINE__);
    }
    ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)L"", 0), "SPI_SETDESKWALLPAPER('') failed\n");
    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
    {
        CheckGetW(L"", Sizes[Index], __LINE__);
        CheckGetA("", Sizes[Index], __LINE__);
    }
}

static
VOID
SetWithStyle(
    _In_ PCWSTR Path,
    _In_ PCWSTR Style,
    _In_ UINT WinIni)
{
    RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"WallpaperStyle", REG_SZ, Style, (lstrlenW(Style) + 1) * sizeof(WCHAR));
    RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"TileWallpaper", REG_SZ, L"0", sizeof(L"0"));
    ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)Path, WinIni), "SPI_SETDESKWALLPAPER(%S) with style %S failed\n",
       Path, Style);
}

static
PUINT32
PaintCurrent(
    _In_ int Width,
    _In_ int Height)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
    PUINT32 Bits = NULL, Copy;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HDC Dc;

    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Copy = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)Width * Height * sizeof(UINT32));
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (!Copy || !Dc || !Bitmap)
    {
        if (Bitmap)
            DeleteObject(Bitmap);
        if (Dc)
            DeleteDC(Dc);
        HeapFree(GetProcessHeap(), 0, Copy);
        return NULL;
    }
    Old = SelectObject(Dc, Bitmap);
    ok(PaintDesktop(Dc), "PaintDesktop failed\n");
    GdiFlush();
    CopyMemory(Copy, Bits, (SIZE_T)Width * Height * sizeof(UINT32));
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    return Copy;
}

static
PUINT32
PaintWithStyle(
    _In_ PCWSTR Path,
    _In_ PCWSTR Style,
    _In_ int Width,
    _In_ int Height)
{
    SetWithStyle(Path, Style, 0);
    return PaintCurrent(Width, Height);
}

static
BOOL
SaveDesktopValue(
    _In_ PCWSTR Name,
    _Out_writes_bytes_(Size) PWSTR Value,
    _In_ DWORD Size,
    _Out_ PBOOL Existed)
{
    LSTATUS Status = RegGetValueW(HKEY_CURRENT_USER, DesktopKey, Name, RRF_RT_REG_SZ, NULL, Value, &Size);

    *Existed = Status == ERROR_SUCCESS;
    return Status == ERROR_SUCCESS || Status == ERROR_FILE_NOT_FOUND;
}

static
VOID
RestoreDesktopValue(
    _In_ PCWSTR Name,
    _In_ PCWSTR Value,
    _In_ BOOL Existed)
{
    LSTATUS Status;

    if (Existed)
        Status = RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, Name, REG_SZ, Value, (lstrlenW(Value) + 1) * sizeof(WCHAR));
    else
        Status = RegDeleteKeyValueW(HKEY_CURRENT_USER, DesktopKey, Name);
    ok(Status == ERROR_SUCCESS, "restoring %S failed with %ld\n", Name, Status);
}

static
VOID
TestSpan(
    _In_ PCWSTR Path)
{
    WCHAR Style[16] = L"", Tile[16] = L"";
    BOOL HadStyle, HadTile;
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    PUINT32 Fill, Span, Center;

    if (GetSystemMetrics(SM_CMONITORS) != 1)
    {
        skip("Span equals Fill only on one monitor, there are %d\n", GetSystemMetrics(SM_CMONITORS));
        return;
    }
    if (!SaveDesktopValue(L"WallpaperStyle", Style, sizeof(Style), &HadStyle) ||
        !SaveDesktopValue(L"TileWallpaper", Tile, sizeof(Tile), &HadTile))
    {
        skip("cannot save how the wallpaper is placed\n");
        return;
    }
    Fill = PaintWithStyle(Path, L"10", Width, Height);
    Span = PaintWithStyle(Path, L"22", Width, Height);
    Center = PaintWithStyle(Path, L"0", Width, Height);
    if (Fill && Span && Center)
    {
        ok(!memcmp(Fill, Span, (SIZE_T)Width * Height * sizeof(UINT32)),
           "Span (WallpaperStyle 22) on one monitor does not paint like Fill: corner 0x%08x instead of 0x%08x\n",
           Span[0], Fill[0]);
        ok(Center[0] != Fill[0], "Center paints the corner like Fill (0x%08x), the comparison proves nothing\n", Fill[0]);
    }
    HeapFree(GetProcessHeap(), 0, Fill);
    HeapFree(GetProcessHeap(), 0, Span);
    HeapFree(GetProcessHeap(), 0, Center);
    RestoreDesktopValue(L"WallpaperStyle", Style, HadStyle);
    RestoreDesktopValue(L"TileWallpaper", Tile, HadTile);
}

/* Windows 11 shows these colors one step off in a channel */
static
BOOL
IsShownAs(
    _In_ COLORREF Color,
    _In_ COLORREF Expected)
{
    return abs(GetRValue(Color) - GetRValue(Expected)) <= 1 && abs(GetGValue(Color) - GetGValue(Expected)) <= 1 &&
           abs(GetBValue(Color) - GetBValue(Expected)) <= 1;
}

/* PaintDesktop places the wallpaper by the screen, whatever window the DC belongs to */
static
VOID
TestPaintDesktopScreenAligned(
    _In_ PCWSTR Path)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    WCHAR Style[16], Tile[16];
    DWORD StyleSize = sizeof(Style), TileSize = sizeof(Tile);
    BOOL HadStyle, HadTile, Saved = FALSE;
    GpBitmap* Bitmap = NULL;
    ULONG_PTR Token;
    HKEY Key;
    HWND Wnd;
    HDC Dc;
    int Width = GetSystemMetrics(SM_CXSCREEN), x, y;
    COLORREF Left, Right;

    if (GdiplusStartup(&Token, &Input, NULL) != Ok)
    {
        skip("no GDI+\n");
        return;
    }
    if (GdipCreateBitmapFromScan0(64, 48, 0, PixelFormat32bppRGB, NULL, &Bitmap) == Ok)
    {
        for (y = 0; y < 48; y++)
            for (x = 0; x < 64; x++)
                GdipBitmapSetPixel(Bitmap, x, y, x < 32 ? 0xFFFF0000 : 0xFF0000FF);
        Saved = SaveImage(Bitmap, L"image/bmp", Path);
        GdipDisposeImage((GpImage*)Bitmap);
    }
    GdiplusShutdown(Token);
    if (!Saved || RegOpenKeyExW(HKEY_CURRENT_USER, DesktopKey, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
    {
        skip("cannot prepare a stretched wallpaper\n");
        return;
    }
    HadStyle = RegQueryValueExW(Key, L"WallpaperStyle", NULL, NULL, (BYTE*)Style, &StyleSize) == ERROR_SUCCESS;
    HadTile = RegQueryValueExW(Key, L"TileWallpaper", NULL, NULL, (BYTE*)Tile, &TileSize) == ERROR_SUCCESS;
    RegSetValueExW(Key, L"WallpaperStyle", 0, REG_SZ, (const BYTE*)L"2", sizeof(L"2"));
    RegSetValueExW(Key, L"TileWallpaper", 0, REG_SZ, (const BYTE*)L"0", sizeof(L"0"));
    ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)Path, 0), "SPI_SETDESKWALLPAPER(%S) failed\n", Path);

    Wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE,
                          Width / 2 - 200, 40, 400, 40, NULL, NULL, NULL, NULL);
    ok(Wnd != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (Wnd != NULL)
    {
        UpdateWindow(Wnd);
        Dc = GetDC(Wnd);
        ok(PaintDesktop(Dc), "PaintDesktop failed\n");
        Left = GetPixel(Dc, 20, 20);
        Right = GetPixel(Dc, 380, 20);
        ok(IsShownAs(Left, RGB(0xFF, 0, 0)), "the window's left side, left of the screen's middle, shows 0x%06lx, expected red\n", Left);
        ok(IsShownAs(Right, RGB(0, 0, 0xFF)), "the window's right side, right of the screen's middle, shows 0x%06lx, expected blue\n", Right);
        ReleaseDC(Wnd, Dc);
        DestroyWindow(Wnd);
    }

    if (HadStyle)
        RegSetValueExW(Key, L"WallpaperStyle", 0, REG_SZ, (const BYTE*)Style, StyleSize);
    else
        RegDeleteValueW(Key, L"WallpaperStyle");
    if (HadTile)
        RegSetValueExW(Key, L"TileWallpaper", 0, REG_SZ, (const BYTE*)Tile, TileSize);
    else
        RegDeleteValueW(Key, L"TileWallpaper");
    RegCloseKey(Key);
}

static
COLORREF
ShownDesktopColor(
    _In_ HWND Shell,
    _In_ POINT Probe)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    HRESULT (WINAPI *pDwmFlush)(VOID) = DwmApi ? (PVOID)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    COLORREF Color;
    HDC Dc;

    RedrawWindow(Shell, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    SendMessageW(Shell, WM_NULL, 0, 0);
    if (pDwmFlush)
        pDwmFlush();
    if (DwmApi)
        FreeLibrary(DwmApi);
    Dc = GetDC(NULL);
    Color = GetPixel(Dc, Probe.x, Probe.y);
    ReleaseDC(NULL, Dc);
    return Color;
}

static
VOID
TestShownWithoutBroadcast(
    _In_ PCWSTR Path)
{
    POINT Probe = { GetSystemMetrics(SM_CXSCREEN) - 40, 40 };
    HWND Shell = GetShellWindow();
    WCHAR Style[16] = L"", Tile[16] = L"";
    BOOL HadStyle, HadTile;
    COLORREF Empty, Shown;

    if (!Shell || GetAncestor(WindowFromPoint(Probe), GA_ROOT) != Shell)
    {
        skip("the desktop is not visible at %ld,%ld\n", Probe.x, Probe.y);
        return;
    }
    if (!SaveDesktopValue(L"WallpaperStyle", Style, sizeof(Style), &HadStyle) ||
        !SaveDesktopValue(L"TileWallpaper", Tile, sizeof(Tile), &HadTile))
    {
        skip("cannot save how the wallpaper is placed\n");
        return;
    }
    RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"WallpaperStyle", REG_SZ, L"2", sizeof(L"2"));
    RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"TileWallpaper", REG_SZ, L"0", sizeof(L"0"));
    ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)L"", 0), "SPI_SETDESKWALLPAPER('') failed\n");
    Empty = ShownDesktopColor(Shell, Probe);
    ok(Empty == GetSysColor(COLOR_BACKGROUND), "without a wallpaper the desktop shows 0x%06lx, expected 0x%06lx\n", Empty,
       GetSysColor(COLOR_BACKGROUND));
    ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)Path, 0), "SPI_SETDESKWALLPAPER(%S) failed\n", Path);
    Shown = ShownDesktopColor(Shell, Probe);
    ok(IsShownAs(Shown, RGB(0xFF, 0, 0)), "after the wallpaper changed without WM_SETTINGCHANGE the desktop shows 0x%06lx, expected red\n",
       Shown);
    RestoreDesktopValue(L"WallpaperStyle", Style, HadStyle);
    RestoreDesktopValue(L"TileWallpaper", Tile, HadTile);
}

typedef UINT32 (*PICTURE_PIXEL)(int x, int y, int Width, int Height);

static
UINT32
BlockPixel(int x, int y, int Width, int Height)
{
    return 0xFF000000 | ((UINT32)(x * 4 / Width) * 0x500000) | ((UINT32)(y * 4 / Height) * 0x5000) | 0x40;
}

static
UINT32
ColumnPixel(int x, int y, int Width, int Height)
{
    return x & 1 ? 0xFFFFFFFF : 0xFF000000;
}

static
UINT32
RedPixel(int x, int y, int Width, int Height)
{
    return 0xFFFF0000;
}

static
UINT32
GreenPixel(int x, int y, int Width, int Height)
{
    return 0xFF00FF00;
}

static
UINT32
WhitePixel(int x, int y, int Width, int Height)
{
    return 0xFFFFFFFF;
}

static
UINT32
ClearPixel(int x, int y, int Width, int Height)
{
    return x < Width / 2 ? 0x80C08040 : 0x00C08040;
}

static
BOOL
CreatePictureAs(
    _In_ PCWSTR Path,
    _In_ PCWSTR MimeType,
    _In_ int Width,
    _In_ int Height,
    _In_ PICTURE_PIXEL Pixel,
    _In_ PixelFormat Format)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    PUINT32 Bits = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)Width * Height * sizeof(UINT32));
    GpBitmap* Bitmap = NULL;
    BOOL Saved = FALSE;
    ULONG_PTR Token;
    int x, y;

    if (Bits && GdiplusStartup(&Token, &Input, NULL) == Ok)
    {
        for (y = 0; y < Height; y++)
            for (x = 0; x < Width; x++)
                Bits[y * Width + x] = Pixel(x, y, Width, Height);
        if (GdipCreateBitmapFromScan0(Width, Height, Width * 4, Format, (BYTE*)Bits, &Bitmap) == Ok)
        {
            Saved = SaveImage(Bitmap, MimeType, Path);
            GdipDisposeImage((GpImage*)Bitmap);
        }
        GdiplusShutdown(Token);
    }
    HeapFree(GetProcessHeap(), 0, Bits);
    ok(Saved, "Cannot create %S\n", Path);
    return Saved;
}

static
BOOL
CreatePicture(
    _In_ PCWSTR Path,
    _In_ PCWSTR MimeType,
    _In_ int Width,
    _In_ int Height,
    _In_ PICTURE_PIXEL Pixel)
{
    return CreatePictureAs(Path, MimeType, Width, Height, Pixel, PixelFormat32bppRGB);
}

static
VOID
CheckBlocks(
    _In_opt_ const UINT32* Shown,
    _In_ int Width,
    _In_ int Height,
    _In_ int Line)
{
    int Row, Column;

    ok_(__FILE__, Line)(Shown != NULL, "The desktop was not painted\n");
    if (!Shown)
        return;
    for (Row = 0; Row < 4; Row++)
    {
        for (Column = 0; Column < 4; Column++)
        {
            int x = (2 * Column + 1) * Width / 8, y = (2 * Row + 1) * Height / 8;
            UINT32 Color = Shown[y * Width + x] & 0xFFFFFF, Expected = BlockPixel(x, y, Width, Height) & 0xFFFFFF;

            ok_(__FILE__, Line)(Color == Expected, "%d,%d shows 0x%06x, expected 0x%06x\n", x, y, Color, Expected);
        }
    }
    ok_(__FILE__, Line)((Shown[0] & 0xFFFFFF) == (BlockPixel(0, 0, Width, Height) & 0xFFFFFF), "The corner shows 0x%06x\n", Shown[0]);
}

static
VOID
TestReducedFill(
    _In_ PCWSTR Png,
    _In_ PCWSTR Bmp)
{
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    PUINT32 FromPng, FromBmp;

    if (!CreatePicture(Png, L"image/png", 2 * Width, 2 * Height, BlockPixel) ||
        !CreatePicture(Bmp, L"image/bmp", 2 * Width, 2 * Height, BlockPixel))
    {
        return;
    }
    FromPng = PaintWithStyle(Png, L"10", Width, Height);
    FromBmp = PaintWithStyle(Bmp, L"10", Width, Height);
    CheckBlocks(FromPng, Width, Height, __LINE__);
    CheckBlocks(FromBmp, Width, Height, __LINE__);
    if (FromPng && FromBmp)
        ok(!memcmp(FromPng, FromBmp, (SIZE_T)Width * Height * sizeof(UINT32)), "The BMP does not paint like the PNG\n");
    HeapFree(GetProcessHeap(), 0, FromPng);
    HeapFree(GetProcessHeap(), 0, FromBmp);
}

static
VOID
CheckEven(
    _In_ PCWSTR Path,
    _In_ int Left,
    _In_ int Right,
    _In_ UINT32 Expected,
    _In_ int Allowed,
    _In_ int Line)
{
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN), x, y, Shift, Wrong = 0;
    PUINT32 Shown = PaintWithStyle(Path, L"10", Width, Height);
    UINT32 First = 0;

    ok_(__FILE__, Line)(Shown != NULL, "The desktop was not painted\n");
    for (y = 0; Shown && y < Height; y++)
    {
        for (x = Left; x < Right; x++)
        {
            UINT32 Color = Shown[y * Width + x];

            if (x >= Width - 320 && y >= Height - 120)
                break;
            for (Shift = 0; Shift < 24; Shift += 8)
                if (abs((int)((Color >> Shift) & 0xFF) - (int)((Expected >> Shift) & 0xFF)) > Allowed) break;
            if (Shift < 24 && !Wrong++)
                First = Color;
        }
    }
    ok_(__FILE__, Line)(Wrong == 0, "%d pixels are not 0x%06x, the first is 0x%06x\n", Wrong, Expected, First & 0xFFFFFF);
    HeapFree(GetProcessHeap(), 0, Shown);
}

static
VOID
TestScaledLook(
    _In_ PCWSTR Png,
    _In_ PCWSTR Bmp)
{
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);

    if (CreatePicture(Bmp, L"image/bmp", 2 * Width, 2 * Height, ColumnPixel))
        CheckEven(Bmp, 2, Width - 2, 0x808080, 3, __LINE__);
    if (CreatePicture(Bmp, L"image/bmp", 2 * Width, 2 * Height, WhitePixel))
        CheckEven(Bmp, 0, Width, 0xFFFFFF, 0, __LINE__);
    if (CreatePicture(Bmp, L"image/bmp", Width / 2, Height / 2, WhitePixel))
        CheckEven(Bmp, 0, Width, 0xFFFFFF, 0, __LINE__);
    if (CreatePictureAs(Png, L"image/png", 2 * Width, 2 * Height, ClearPixel, PixelFormat32bppARGB))
        CheckEven(Png, 0, Width, 0xC08040, 1, __LINE__);
}

static
VOID
TestTranscodedFullSize(
    _In_ PCWSTR Png,
    _In_ PCWSTR Transcoded)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    UINT CopyWidth = 0, CopyHeight = 0;
    GpBitmap* Bitmap = NULL;
    ULONG_PTR Token;

    SetWithStyle(Png, L"10", SPIF_UPDATEINIFILE);
    if (GdiplusStartup(&Token, &Input, NULL) != Ok)
    {
        skip("no GDI+\n");
        return;
    }
    ok(GdipCreateBitmapFromFile(Transcoded, &Bitmap) == Ok, "Cannot load %S\n", Transcoded);
    if (Bitmap)
    {
        GdipGetImageWidth((GpImage*)Bitmap, &CopyWidth);
        GdipGetImageHeight((GpImage*)Bitmap, &CopyHeight);
        GdipDisposeImage((GpImage*)Bitmap);
    }
    GdiplusShutdown(Token);
    ok(CopyWidth == 2 * Width && CopyHeight == 2 * Height, "The copy is %ux%u, expected %dx%d\n", CopyWidth, CopyHeight,
       2 * Width, 2 * Height);
}

static
DWORD
WINAPI
SetUnawareThread(
    _In_ PVOID Path)
{
    DPI_AWARENESS_CONTEXT (WINAPI *pSetContext)(DPI_AWARENESS_CONTEXT) =
        (PVOID)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext");

    if (!pSetContext || !pSetContext(DPI_AWARENESS_CONTEXT_UNAWARE))
        return FALSE;
    SetWithStyle(Path, L"10", 0);
    return TRUE;
}

static
VOID
TestReducedUnaware(
    _In_ PCWSTR Png)
{
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    PUINT32 Shown;
    HANDLE Thread;
    DWORD Set = FALSE;

    SetWithStyle(L"", L"10", 0);
    Thread = CreateThread(NULL, 0, SetUnawareThread, (PVOID)Png, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return;
    WaitForSingleObject(Thread, INFINITE);
    GetExitCodeThread(Thread, &Set);
    CloseHandle(Thread);
    if (!Set)
    {
        skip("no DPI unaware threads\n");
        return;
    }
    Shown = PaintCurrent(Width, Height);
    CheckBlocks(Shown, Width, Height, __LINE__);
    HeapFree(GetProcessHeap(), 0, Shown);
}

static
VOID
CheckShown(
    _In_ UINT32 Expected,
    _In_ int Line)
{
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    PUINT32 Shown = PaintCurrent(Width, Height);

    ok_(__FILE__, Line)(Shown && (Shown[Height / 2 * Width + Width / 2] & 0xFFFFFF) == Expected, "The desktop shows 0x%06x, expected 0x%06x\n",
                        Shown ? Shown[Height / 2 * Width + Width / 2] : 0, Expected);
    HeapFree(GetProcessHeap(), 0, Shown);
}

static
VOID
DamagePicture(
    _In_ PCWSTR File)
{
    static const BYTE Garbage[64] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0xFF };
    DWORD Written = 0;
    HANDLE Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    ok(Handle != INVALID_HANDLE_VALUE, "Cannot open %S\n", File);
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(Handle, Garbage, sizeof(Garbage), &Written, NULL) && Written == sizeof(Garbage), "Cannot write %S\n", File);
    CloseHandle(Handle);
}

static
VOID
TestFileGone(
    _In_ PCWSTR Red,
    _In_ PCWSTR Green)
{
    if (!CreatePicture(Red, L"image/png", 64, 48, RedPixel) || !CreatePicture(Green, L"image/png", 64, 48, GreenPixel))
        return;
    SetWithStyle(Red, L"2", SPIF_UPDATEINIFILE);
    DeleteFileW(Red);
    SetWithStyle(L"", L"2", 0);
    SetWithStyle(Red, L"2", 0);
    CheckShown(0xFF0000, __LINE__);

    SetWithStyle(Green, L"2", 0);
    CheckShown(0x00FF00, __LINE__);
    DeleteFileW(Green);
    SetWithStyle(Green, L"2", 0);
    CheckShown(0x00FF00, __LINE__);

    if (!CreatePicture(Red, L"image/png", 64, 48, RedPixel))
        return;
    SetWithStyle(Red, L"2", 0);
    CheckShown(0xFF0000, __LINE__);
    DamagePicture(Red);
    SetWithStyle(Red, L"2", 0);
    CheckShown(0xFF0000, __LINE__);
    DeleteFileW(Red);
}

static
VOID
TestStyleReload(
    _In_ PCWSTR Png)
{
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN), x;
    PUINT32 Shown;

    if (!CreatePicture(Png, L"image/png", 2 * Width, 2 * Height, ColumnPixel))
        return;
    SetWithStyle(Png, L"10", 0);
    Shown = PaintWithStyle(Png, L"0", Width, Height);
    ok(Shown != NULL, "The desktop was not painted\n");
    for (x = 0; Shown && x < 8; x++)
    {
        UINT32 Color = Shown[Height / 2 * Width + Width / 2 + x] & 0xFFFFFF, Next = Shown[Height / 2 * Width + Width / 2 + x + 1] & 0xFFFFFF;

        ok((Color ^ Next) == 0xFFFFFF, "Column %d shows 0x%06x beside 0x%06x\n", x, Color, Next);
    }
    HeapFree(GetProcessHeap(), 0, Shown);
}

static
VOID
TestWallpaperReload(
    _In_ PCWSTR Png)
{
    DEVMODEW Current = { { 0 } }, Mode = { { 0 } }, Small = { { 0 } };
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    PUINT32 Reloaded, Fresh;
    DWORD Index;
    HWND Shell = GetShellWindow();

    Current.dmSize = Mode.dmSize = sizeof(Mode);
    if (!Shell || GetSystemMetrics(SM_CMONITORS) != 1 || !EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Current))
    {
        skip("The wallpaper is reloaded by the shell, tested on one monitor\n");
        return;
    }
    for (Index = 0; EnumDisplaySettingsW(NULL, Index, &Mode); Index++)
    {
        if (Mode.dmPelsWidth < Current.dmPelsWidth && Mode.dmPelsHeight < Current.dmPelsHeight &&
            Mode.dmBitsPerPel == Current.dmBitsPerPel && Mode.dmPelsWidth > Small.dmPelsWidth)
        {
            Small = Mode;
        }
    }
    if (!Small.dmPelsWidth)
    {
        skip("There is no smaller mode\n");
        return;
    }
    if (!CreatePicture(Png, L"image/png", Width * 3 / 2, Height * 3 / 2, ColumnPixel))
        return;
    if (ChangeDisplaySettingsW(&Small, 0) != DISP_CHANGE_SUCCESSFUL)
    {
        skip("The smaller mode cannot be set\n");
        return;
    }
    SendMessageW(Shell, WM_NULL, 0, 0);
    Sleep(3000);
    SetWithStyle(Png, L"10", 0);
    ok_long(ChangeDisplaySettingsW(&Current, 0), DISP_CHANGE_SUCCESSFUL);
    Sleep(3000);
    SendMessageW(Shell, WM_NULL, 0, 0);
    Reloaded = PaintCurrent(Width, Height);
    Fresh = PaintWithStyle(Png, L"10", Width, Height);
    ok(Reloaded && Fresh && !memcmp(Reloaded, Fresh, (SIZE_T)Width * Height * sizeof(UINT32)),
       "The wallpaper was not reloaded for the larger mode\n");
    HeapFree(GetProcessHeap(), 0, Reloaded);
    HeapFree(GetProcessHeap(), 0, Fresh);
}

static
VOID
TestReduced(
    _In_ PCWSTR Png,
    _In_ PCWSTR Bmp,
    _In_ PCWSTR Transcoded)
{
    WCHAR Style[16] = L"", Tile[16] = L"";
    BOOL HadStyle, HadTile;

    if (!SaveDesktopValue(L"WallpaperStyle", Style, sizeof(Style), &HadStyle) ||
        !SaveDesktopValue(L"TileWallpaper", Tile, sizeof(Tile), &HadTile))
    {
        skip("cannot save how the wallpaper is placed\n");
        return;
    }
    if (GetSystemMetrics(SM_CMONITORS) == 1)
    {
        TestReducedFill(Png, Bmp);
        TestTranscodedFullSize(Png, Transcoded);
        TestReducedUnaware(Png);
        TestStyleReload(Png);
        TestWallpaperReload(Png);
        TestScaledLook(Png, Bmp);
    }
    else
    {
        skip("The reduced pictures are compared on one monitor\n");
    }
    TestFileGone(Png, Bmp);
    RestoreDesktopValue(L"WallpaperStyle", Style, HadStyle);
    RestoreDesktopValue(L"TileWallpaper", Tile, HadTile);
}

START_TEST(DeskWallpaper)
{
    WCHAR Original[MAX_PATH + 1], Temp[MAX_PATH], Png[MAX_PATH], Jpg[MAX_PATH], Bmp[MAX_PATH], Missing[MAX_PATH], Transcoded[MAX_PATH];
    DWORD Length, CountBefore, CountAfter;

    Original[0] = UNICODE_NULL;
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, ARRAYSIZE(Original), Original, 0);

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    ok(Length != 0 && Length < ARRAYSIZE(Temp), "GetTempPathW failed\n");
    Length = GetEnvironmentVariableW(L"APPDATA", Transcoded, ARRAYSIZE(Transcoded));
    ok(Length != 0 && Length < ARRAYSIZE(Transcoded), "APPDATA is not set\n");
    lstrcatW(Transcoded, L"\\Microsoft\\Windows\\Themes\\TranscodedWallpaper");
    _snwprintf(Png, ARRAYSIZE(Png), L"%swp_test.png", Temp);
    _snwprintf(Jpg, ARRAYSIZE(Jpg), L"%swp_test.jpg", Temp);
    _snwprintf(Bmp, ARRAYSIZE(Bmp), L"%swp_test.bmp", Temp);
    _snwprintf(Missing, ARRAYSIZE(Missing), L"%swp_missing.png", Temp);
    DeleteFileW(Missing);

    if (!CreateImages(Png, Jpg, Bmp))
    {
        skip("Cannot create the test images\n");
        return;
    }

    CountBefore = QueryTranscodedCount();
    CheckWallpaper(Png, Transcoded, 0x474E5089, 0xFFFFFFFF, __LINE__);
    CheckWallpaper(Jpg, Transcoded, 0x00FFD8FF, 0x00FFFFFF, __LINE__);
    CheckWallpaper(Bmp, Transcoded, 0x00FFD8FF, 0x00FFFFFF, __LINE__);
    CheckWallpaper(Missing, Transcoded, 0x00FFD8FF, 0x00FFFFFF, __LINE__);
    CountAfter = QueryTranscodedCount();
    printf("TranscodedImageCount went from %lu to %lu\n", CountBefore, CountAfter);
    TestGetBuffer(Bmp);
    TestSpan(Bmp);
    TestShownWithoutBroadcast(Bmp);
    TestPaintDesktopScreenAligned(Bmp);
    TestReduced(Png, Bmp, Transcoded);

    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Original, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    DeleteFileW(Png);
    DeleteFileW(Jpg);
    DeleteFileW(Bmp);
}
