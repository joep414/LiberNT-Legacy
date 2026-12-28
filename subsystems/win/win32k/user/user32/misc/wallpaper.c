/*
 * PROJECT:     LiberNT user32
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Desktop wallpaper decoding for image formats win32k cannot load
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <user32.h>
#include <objbase.h>
#include <gdiplus.h>
#include <strsafe.h>
#include "wallpaperfit.h"

static const WCHAR PersonalizationKey[] = L"Software\\LiberNT\\Personalization";
static const WCHAR TranscodedSourceValue[] = L"TranscodedWallpaperSource";

typedef GpStatus (WINGDIPAPI *PGDIPLUS_STARTUP)(ULONG_PTR*, const struct GdiplusStartupInput*, struct GdiplusStartupOutput*);
typedef VOID (WINGDIPAPI *PGDIPLUS_SHUTDOWN)(ULONG_PTR);
typedef GpStatus (WINGDIPAPI *PGDIP_CREATE_BITMAP_FROM_FILE)(GDIPCONST WCHAR*, GpBitmap**);
typedef GpStatus (WINGDIPAPI *PGDIP_DISPOSE_IMAGE)(GpImage*);
typedef GpStatus (WINGDIPAPI *PGDIP_GET_IMAGE_SIZE)(GpImage*, UINT*);
typedef GpStatus (WINGDIPAPI *PGDIP_LOCK_BITS)(GpBitmap*, GDIPCONST GpRect*, UINT, PixelFormat, BitmapData*);
typedef GpStatus (WINGDIPAPI *PGDIP_UNLOCK_BITS)(GpBitmap*, BitmapData*);
typedef GpStatus (WINGDIPAPI *PGDIP_GET_RAW_FORMAT)(GpImage*, GUID*);
typedef GpStatus (WINGDIPAPI *PGDIP_ENCODERS_SIZE)(UINT*, UINT*);
typedef GpStatus (WINGDIPAPI *PGDIP_ENCODERS)(UINT, UINT, ImageCodecInfo*);
typedef GpStatus (WINGDIPAPI *PGDIP_SAVE_IMAGE)(GpImage*, GDIPCONST WCHAR*, GDIPCONST CLSID*, GDIPCONST EncoderParameters*);
typedef GpStatus (WINGDIPAPI *PGDIP_CREATE_BITMAP_FROM_SCAN0)(INT, INT, INT, PixelFormat, BYTE*, GpBitmap**);
typedef GpStatus (WINGDIPAPI *PGDIP_GET_GRAPHICS)(GpImage*, GpGraphics**);
typedef GpStatus (WINGDIPAPI *PGDIP_DELETE_GRAPHICS)(GpGraphics*);
typedef GpStatus (WINGDIPAPI *PGDIP_SET_INTERPOLATION)(GpGraphics*, InterpolationMode);
typedef GpStatus (WINGDIPAPI *PGDIP_SET_PIXEL_OFFSET)(GpGraphics*, PixelOffsetMode);
typedef GpStatus (WINGDIPAPI *PGDIP_SET_COMPOSITING)(GpGraphics*, CompositingMode);
typedef GpStatus (WINGDIPAPI *PGDIP_CREATE_ATTRIBUTES)(GpImageAttributes**);
typedef GpStatus (WINGDIPAPI *PGDIP_DISPOSE_ATTRIBUTES)(GpImageAttributes*);
typedef GpStatus (WINGDIPAPI *PGDIP_SET_WRAP)(GpImageAttributes*, WrapMode, ARGB, BOOL);
typedef GpStatus (WINGDIPAPI *PGDIP_DRAW_IMAGE)(GpGraphics*, GpImage*, INT, INT, INT, INT, INT, INT, INT, INT, GpUnit,
                                                GDIPCONST GpImageAttributes*, DrawImageAbort, VOID*);

static
BOOL
UserGetTranscodedWallpaperPath(
    _Out_writes_(MAX_PATH) PWSTR Path,
    _In_ BOOL Create)
{
    static const PCWSTR Parts[] = { L"\\Microsoft", L"\\Windows", L"\\Themes" };
    DWORD Length;
    ULONG Index;

    Length = GetEnvironmentVariableW(L"APPDATA", Path, MAX_PATH);
    if (Length == 0 || Length >= MAX_PATH)
        return FALSE;

    for (Index = 0; Index < ARRAYSIZE(Parts); Index++)
    {
        if (FAILED(StringCchCatW(Path, MAX_PATH, Parts[Index])))
            return FALSE;
        if (Create && !CreateDirectoryW(Path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
    }

    return SUCCEEDED(StringCchCatW(Path, MAX_PATH, L"\\TranscodedWallpaper"));
}

static
BOOL
UserReadWallpaperHeader(
    _In_ PCWSTR Source,
    _Out_ PBOOL IsBitmap,
    _Out_ PSIZE Size)
{
    BYTE Header[sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)];
    const BITMAPINFOHEADER* Info = (const BITMAPINFOHEADER*)(Header + sizeof(BITMAPFILEHEADER));
    BITMAPINFOHEADER Copy;
    DWORD Read = 0;
    HANDLE File;
    BOOL Ret;

    *IsBitmap = FALSE;
    Size->cx = Size->cy = 0;
    File = CreateFileW(Source, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    Ret = ReadFile(File, Header, sizeof(Header), &Read, NULL) && Read >= sizeof(WORD);
    CloseHandle(File);
    if (!Ret)
        return FALSE;

    *IsBitmap = Header[0] == 'B' && Header[1] == 'M';
    if (*IsBitmap && Read == sizeof(Header))
    {
        CopyMemory(&Copy, Info, sizeof(Copy));
        if (Copy.biSize >= sizeof(Copy) && Copy.biWidth > 0 && Copy.biHeight != 0 && Copy.biHeight != MINLONG)
        {
            Size->cx = Copy.biWidth;
            Size->cy = abs(Copy.biHeight);
        }
    }
    return TRUE;
}

static
UINT
UserReadDesktopNumber(
    _In_ PCWSTR Name)
{
    WCHAR Value[16];
    DWORD Size = sizeof(Value);

    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", Name, RRF_RT_REG_SZ, NULL, Value, &Size) != ERROR_SUCCESS)
        return 0;
    return wcstoul(Value, NULL, 10);
}

static
UINT
UserGetMonitorSizes(
    _Out_writes_(Count) SIZE* Sizes,
    _In_ UINT Count)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    UINT Index, Found = 0;

    Device.cb = sizeof(Device);
    for (Index = 0; EnumDisplayDevicesW(NULL, Index, &Device, 0); Index++)
    {
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            continue;
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (Found == Count || !EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Mode))
            return 0;
        Sizes[Found].cx = Mode.dmPelsWidth;
        Sizes[Found++].cy = Mode.dmPelsHeight;
    }
    return Found;
}

static
BOOL
UserFitWallpaperToMonitors(
    _In_ SIZE Image,
    _Out_ PRECT Source,
    _Out_ PSIZE Target)
{
    SIZE Monitors[16];

    return UserFitWallpaper(UserReadDesktopNumber(L"TileWallpaper") != 0, UserReadDesktopNumber(L"WallpaperStyle"), Image,
                            Monitors, UserGetMonitorSizes(Monitors, ARRAYSIZE(Monitors)), Source, Target);
}

static
BOOL
UserIsTranscodedFrom(
    _In_ PCWSTR Source)
{
    WCHAR Recorded[MAX_PATH + 1];
    DWORD Size = sizeof(Recorded);

    return RegGetValueW(HKEY_CURRENT_USER, PersonalizationKey, TranscodedSourceValue, RRF_RT_REG_SZ, NULL,
                        Recorded, &Size) == ERROR_SUCCESS && lstrcmpiW(Recorded, Source) == 0;
}

static
HBITMAP
UserCreateWallpaperBitmap(
    _In_ const BitmapData* Data)
{
    BITMAPINFO Info = { { 0 } };
    HBITMAP Bitmap;
    HDC Dc;

    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = Data->Width;
    Info.bmiHeader.biHeight = -(LONG)Data->Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;

    Dc = GetDC(NULL);
    if (!Dc)
        return NULL;
    Bitmap = CreateDIBitmap(Dc, &Info.bmiHeader, CBM_INIT, Data->Scan0, &Info, DIB_RGB_COLORS);
    ReleaseDC(NULL, Dc);
    return Bitmap;
}

static
BOOL
UserScaleWallpaper(
    _In_ HMODULE Gdiplus,
    _In_ const BitmapData* Data,
    _In_ const BitmapData* Scaled)
{
    PGDIP_CREATE_BITMAP_FROM_SCAN0 CreateBitmap = (PGDIP_CREATE_BITMAP_FROM_SCAN0)GetProcAddress(Gdiplus, "GdipCreateBitmapFromScan0");
    PGDIP_DISPOSE_IMAGE DisposeImage = (PGDIP_DISPOSE_IMAGE)GetProcAddress(Gdiplus, "GdipDisposeImage");
    PGDIP_GET_GRAPHICS GetGraphics = (PGDIP_GET_GRAPHICS)GetProcAddress(Gdiplus, "GdipGetImageGraphicsContext");
    PGDIP_DELETE_GRAPHICS DeleteGraphics = (PGDIP_DELETE_GRAPHICS)GetProcAddress(Gdiplus, "GdipDeleteGraphics");
    PGDIP_SET_INTERPOLATION SetInterpolation = (PGDIP_SET_INTERPOLATION)GetProcAddress(Gdiplus, "GdipSetInterpolationMode");
    PGDIP_SET_PIXEL_OFFSET SetPixelOffset = (PGDIP_SET_PIXEL_OFFSET)GetProcAddress(Gdiplus, "GdipSetPixelOffsetMode");
    PGDIP_SET_COMPOSITING SetCompositing = (PGDIP_SET_COMPOSITING)GetProcAddress(Gdiplus, "GdipSetCompositingMode");
    PGDIP_CREATE_ATTRIBUTES CreateAttributes = (PGDIP_CREATE_ATTRIBUTES)GetProcAddress(Gdiplus, "GdipCreateImageAttributes");
    PGDIP_DISPOSE_ATTRIBUTES DisposeAttributes = (PGDIP_DISPOSE_ATTRIBUTES)GetProcAddress(Gdiplus, "GdipDisposeImageAttributes");
    PGDIP_SET_WRAP SetWrap = (PGDIP_SET_WRAP)GetProcAddress(Gdiplus, "GdipSetImageAttributesWrapMode");
    PGDIP_DRAW_IMAGE DrawImage = (PGDIP_DRAW_IMAGE)GetProcAddress(Gdiplus, "GdipDrawImageRectRectI");
    GpImageAttributes* Attributes = NULL;
    GpGraphics* Graphics = NULL;
    GpBitmap *From = NULL, *To = NULL;
    BOOL Drawn;

    if (!CreateBitmap || !DisposeImage || !GetGraphics || !DeleteGraphics || !SetInterpolation || !SetPixelOffset ||
        !SetCompositing || !CreateAttributes || !DisposeAttributes || !SetWrap || !DrawImage)
    {
        return FALSE;
    }

    Drawn = CreateBitmap(Data->Width, Data->Height, Data->Stride, PixelFormat32bppRGB, Data->Scan0, &From) == Ok &&
            CreateBitmap(Scaled->Width, Scaled->Height, Scaled->Stride, PixelFormat32bppRGB, Scaled->Scan0, &To) == Ok &&
            GetGraphics((GpImage*)To, &Graphics) == Ok &&
            CreateAttributes(&Attributes) == Ok &&
            SetWrap(Attributes, WrapModeTileFlipXY, 0, FALSE) == Ok &&
            SetInterpolation(Graphics, InterpolationModeHighQualityBicubic) == Ok &&
            SetPixelOffset(Graphics, PixelOffsetModeHighQuality) == Ok &&
            SetCompositing(Graphics, CompositingModeSourceCopy) == Ok &&
            DrawImage(Graphics, (GpImage*)From, 0, 0, Scaled->Width, Scaled->Height, 0, 0, Data->Width, Data->Height,
                      UnitPixel, Attributes, NULL, NULL) == Ok;

    if (Attributes)
        DisposeAttributes(Attributes);
    if (Graphics)
        DeleteGraphics(Graphics);
    if (To)
        DisposeImage((GpImage*)To);
    if (From)
        DisposeImage((GpImage*)From);
    return Drawn;
}

static
HBITMAP
UserCreateReducedWallpaper(
    _In_ HMODULE Gdiplus,
    _In_ const BitmapData* Data,
    _In_ SIZE Target)
{
    BitmapData Reduced = { 0 };
    HBITMAP Bitmap = NULL;

    Reduced.Width = Target.cx;
    Reduced.Height = Target.cy;
    Reduced.Stride = Target.cx * sizeof(UINT32);
    Reduced.Scan0 = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)Target.cx * Target.cy * sizeof(UINT32));
    if (!Reduced.Scan0)
        return NULL;
    if (UserScaleWallpaper(Gdiplus, Data, &Reduced))
        Bitmap = UserCreateWallpaperBitmap(&Reduced);
    HeapFree(GetProcessHeap(), 0, Reduced.Scan0);
    return Bitmap;
}

static
BOOL
UserSaveTranscodedWallpaper(
    _In_ HMODULE Gdiplus,
    _In_ GpImage* Image,
    _In_ PCWSTR Transcoded)
{
    PGDIP_GET_RAW_FORMAT GetRawFormat = (PGDIP_GET_RAW_FORMAT)GetProcAddress(Gdiplus, "GdipGetImageRawFormat");
    PGDIP_ENCODERS_SIZE GetSize = (PGDIP_ENCODERS_SIZE)GetProcAddress(Gdiplus, "GdipGetImageEncodersSize");
    PGDIP_ENCODERS GetEncoders = (PGDIP_ENCODERS)GetProcAddress(Gdiplus, "GdipGetImageEncoders");
    PGDIP_SAVE_IMAGE SaveImage = (PGDIP_SAVE_IMAGE)GetProcAddress(Gdiplus, "GdipSaveImageToFile");
    ImageCodecInfo* Codecs;
    UINT Count = 0, Size = 0, Index;
    BOOL Saved = FALSE;
    GUID Format;

    if (!GetRawFormat || !GetSize || !GetEncoders || !SaveImage ||
        GetRawFormat(Image, &Format) != Ok || GetSize(&Count, &Size) != Ok || Size == 0)
    {
        return FALSE;
    }

    Codecs = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Codecs)
        return FALSE;

    if (GetEncoders(Count, Size, Codecs) == Ok)
    {
        for (Index = 0; Index < Count; Index++)
        {
            if (IsEqualGUID(&Codecs[Index].FormatID, &Format))
            {
                SetFileAttributesW(Transcoded, FILE_ATTRIBUTE_NORMAL);
                Saved = SaveImage(Image, Transcoded, &Codecs[Index].Clsid, NULL) == Ok;
                break;
            }
        }
    }

    HeapFree(GetProcessHeap(), 0, Codecs);
    return Saved;
}

HBITMAP
UserLoadWallpaperBitmap(
    _In_ PCWSTR Source,
    _In_ UINT WinIni,
    _Out_ PBOOL Loadable)
{
    PGDIPLUS_STARTUP Startup;
    PGDIPLUS_SHUTDOWN Shutdown;
    PGDIP_CREATE_BITMAP_FROM_FILE CreateBitmap;
    PGDIP_DISPOSE_IMAGE DisposeImage;
    PGDIP_GET_IMAGE_SIZE GetWidth, GetHeight;
    PGDIP_LOCK_BITS LockBits;
    PGDIP_UNLOCK_BITS UnlockBits;
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    WCHAR Transcoded[MAX_PATH];
    PCWSTR File = Source;
    ULONG_PTR Token = 0;
    GpBitmap* Image = NULL;
    BitmapData Data;
    GpRect Rect;
    HMODULE Gdiplus;
    HBITMAP Bitmap = NULL;
    UINT Width, Height;
    SIZE Size, Target;
    RECT Part;
    BOOL IsBitmap, Reduce;

    *Loadable = TRUE;
    if (!*Source)
        return NULL;
    if (!UserReadWallpaperHeader(Source, &IsBitmap, &Size))
    {
        *Loadable = FALSE;
        if (!UserIsTranscodedFrom(Source) || !UserGetTranscodedWallpaperPath(Transcoded, FALSE) ||
            !UserReadWallpaperHeader(Transcoded, &IsBitmap, &Size))
        {
            return NULL;
        }
        File = Transcoded;
    }
    else
    {
        *Loadable = IsBitmap;
    }
    if (IsBitmap && (!Size.cx || !UserFitWallpaperToMonitors(Size, &Part, &Target)))
        return NULL;

    Gdiplus = LoadLibraryW(L"gdiplus.dll");
    if (!Gdiplus)
        return NULL;

    Startup = (PGDIPLUS_STARTUP)GetProcAddress(Gdiplus, "GdiplusStartup");
    Shutdown = (PGDIPLUS_SHUTDOWN)GetProcAddress(Gdiplus, "GdiplusShutdown");
    CreateBitmap = (PGDIP_CREATE_BITMAP_FROM_FILE)GetProcAddress(Gdiplus, "GdipCreateBitmapFromFile");
    DisposeImage = (PGDIP_DISPOSE_IMAGE)GetProcAddress(Gdiplus, "GdipDisposeImage");
    GetWidth = (PGDIP_GET_IMAGE_SIZE)GetProcAddress(Gdiplus, "GdipGetImageWidth");
    GetHeight = (PGDIP_GET_IMAGE_SIZE)GetProcAddress(Gdiplus, "GdipGetImageHeight");
    LockBits = (PGDIP_LOCK_BITS)GetProcAddress(Gdiplus, "GdipBitmapLockBits");
    UnlockBits = (PGDIP_UNLOCK_BITS)GetProcAddress(Gdiplus, "GdipBitmapUnlockBits");

    if (Startup && Shutdown && CreateBitmap && DisposeImage && GetWidth && GetHeight && LockBits && UnlockBits &&
        Startup(&Token, &Input, NULL) == Ok)
    {
        if (CreateBitmap(File, &Image) == Ok)
        {
            if (GetWidth((GpImage*)Image, &Width) == Ok && GetHeight((GpImage*)Image, &Height) == Ok &&
                Width && Height && Width <= MAXLONG / 4 && Height <= MAXLONG)
            {
                Size.cx = Width;
                Size.cy = Height;
                Reduce = UserFitWallpaperToMonitors(Size, &Part, &Target);
                if (Reduce)
                {
                    Rect.X = Part.left;
                    Rect.Y = Part.top;
                    Rect.Width = Part.right - Part.left;
                    Rect.Height = Part.bottom - Part.top;
                    if (LockBits(Image, &Rect, ImageLockModeRead, PixelFormat32bppRGB, &Data) == Ok)
                    {
                        Bitmap = UserCreateReducedWallpaper(Gdiplus, &Data, Target);
                        UnlockBits(Image, &Data);
                    }
                }
                if (!Bitmap && !IsBitmap)
                {
                    Rect.X = 0;
                    Rect.Y = 0;
                    Rect.Width = Width;
                    Rect.Height = Height;
                    if (LockBits(Image, &Rect, ImageLockModeRead, PixelFormat32bppRGB, &Data) == Ok)
                    {
                        if (Data.Stride == (INT)(Width * 4))
                            Bitmap = UserCreateWallpaperBitmap(&Data);
                        UnlockBits(Image, &Data);
                    }
                }
            }
            if (Bitmap && !IsBitmap && File == Source && (WinIni & SPIF_UPDATEINIFILE) &&
                UserGetTranscodedWallpaperPath(Transcoded, TRUE) && lstrcmpiW(Source, Transcoded) != 0)
            {
                RegDeleteKeyValueW(HKEY_CURRENT_USER, PersonalizationKey, TranscodedSourceValue);
                if (UserSaveTranscodedWallpaper(Gdiplus, (GpImage*)Image, Transcoded))
                {
                    RegSetKeyValueW(HKEY_CURRENT_USER, PersonalizationKey, TranscodedSourceValue, REG_SZ, Source,
                                    (lstrlenW(Source) + 1) * sizeof(WCHAR));
                }
            }
            DisposeImage((GpImage*)Image);
        }
        Shutdown(Token);
    }

    FreeLibrary(Gdiplus);
    if (Bitmap)
        *Loadable = TRUE;
    return Bitmap;
}
