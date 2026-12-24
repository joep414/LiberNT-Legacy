/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creating the Start button scales each of its three images from the artwork once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "traywndhost.h"
#include "base/shell/explorer/startbutton.cpp"

#define ARTWORK_SIZE 640
#define LIST_IMAGES 5

struct TEST_BITMAP
{
    DIBSECTION Dib;
    BYTE *Bits;
};

struct TEST_LIST
{
    INT Size;
    INT Count;
    DWORD *Images[LIST_IMAGES];
};

static COLORREF Material;
static BOOL Modern;
static UINT FailResource;
static BOOL NoIcon;
static UINT Decodes, ArtworkScales, LiveBitmaps, LiveLists;
static UINT CurrentResource;

static BYTE ResourceColor(UINT Resource)
{
    return (BYTE)(0x10 * (Resource - IDI_STARTORB + 1));
}

template<class T>
class TestObject : public T
{
public:
    LONG References = 1;

    virtual ~TestObject() {}
    STDMETHOD(QueryInterface)(REFIID, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
    STDMETHOD_(ULONG, AddRef)() override { return ++References; }
    STDMETHOD_(ULONG, Release)() override
    {
        ULONG Count = --References;
        if (!Count)
            delete this;
        return Count;
    }
};

template<class T>
class TestSource : public TestObject<T>
{
public:
    UINT Resource = 0;
    UINT Size = ARTWORK_SIZE;

    STDMETHOD(GetSize)(UINT *Width, UINT *Height) override { *Width = *Height = Size; return S_OK; }
    STDMETHOD(GetPixelFormat)(WICPixelFormatGUID *) override { return E_NOTIMPL; }
    STDMETHOD(GetResolution)(double *, double *) override { return E_NOTIMPL; }
    STDMETHOD(CopyPalette)(IWICPalette *) override { return E_NOTIMPL; }
    STDMETHOD(CopyPixels)(const WICRect *Rect, UINT Stride, UINT BufferSize, BYTE *Buffer) override
    {
        CHECK(!Rect && Stride == Size * 4 && BufferSize == Size * Size * 4);
        for (UINT y = 0; y < Size; y++)
        {
            for (UINT x = 0; x < Size; x++)
            {
                BOOL Inside = x >= Size / 4 && x < Size - Size / 4 && y >= Size / 4 && y < Size - Size / 4;
                BYTE *Pixel = Buffer + y * Stride + x * 4;

                memset(Pixel, Inside ? ResourceColor(Resource) : 0, 3);
                Pixel[3] = Inside ? 255 : 0;
            }
        }
        return S_OK;
    }
};

class TestFrame : public TestSource<IWICBitmapFrameDecode>
{
public:
    STDMETHOD(GetMetadataQueryReader)(IWICMetadataQueryReader **) override { return E_NOTIMPL; }
    STDMETHOD(GetColorContexts)(UINT, IWICColorContext **, UINT *) override { return E_NOTIMPL; }
    STDMETHOD(GetThumbnail)(IWICBitmapSource **) override { return E_NOTIMPL; }
};

class TestConverter : public TestSource<IWICFormatConverter>
{
public:
    STDMETHOD(Initialize)(IWICBitmapSource *Source, REFWICPixelFormatGUID, WICBitmapDitherType, IWICPalette *, double,
                          WICBitmapPaletteType) override
    {
        Resource = ((TestFrame *)Source)->Resource;
        return S_OK;
    }
    STDMETHOD(CanConvert)(REFWICPixelFormatGUID, REFWICPixelFormatGUID, BOOL *) override { return E_NOTIMPL; }
};

class TestScaler : public TestSource<IWICBitmapScaler>
{
public:
    STDMETHOD(Initialize)(IWICBitmapSource *Source, UINT Width, UINT Height, WICBitmapInterpolationMode) override
    {
        CHECK(Width == Height);
        Resource = ((TestConverter *)Source)->Resource;
        Size = Width;
        ArtworkScales++;
        return S_OK;
    }
};

class TestDecoder : public TestObject<IWICBitmapDecoder>
{
public:
    UINT Resource;

    STDMETHOD(QueryCapability)(IStream *, DWORD *) override { return E_NOTIMPL; }
    STDMETHOD(Initialize)(IStream *, WICDecodeOptions) override { return E_NOTIMPL; }
    STDMETHOD(GetContainerFormat)(GUID *) override { return E_NOTIMPL; }
    STDMETHOD(GetDecoderInfo)(IWICBitmapDecoderInfo **) override { return E_NOTIMPL; }
    STDMETHOD(CopyPalette)(IWICPalette *) override { return E_NOTIMPL; }
    STDMETHOD(GetMetadataQueryReader)(IWICMetadataQueryReader **) override { return E_NOTIMPL; }
    STDMETHOD(GetPreview)(IWICBitmapSource **) override { return E_NOTIMPL; }
    STDMETHOD(GetColorContexts)(UINT, IWICColorContext **, UINT *) override { return E_NOTIMPL; }
    STDMETHOD(GetThumbnail)(IWICBitmapSource **) override { return E_NOTIMPL; }
    STDMETHOD(GetFrameCount)(UINT *) override { return E_NOTIMPL; }
    STDMETHOD(GetFrame)(UINT, IWICBitmapFrameDecode **Frame) override
    {
        TestFrame *Object = new TestFrame;
        Object->Resource = Resource;
        *Frame = Object;
        return S_OK;
    }
};

class TestFactory : public TestObject<IWICImagingFactory>
{
public:
    STDMETHOD(CreateDecoderFromStream)(IStream *, const GUID *, WICDecodeOptions, IWICBitmapDecoder **Decoder) override
    {
        if (CurrentResource == FailResource)
            return E_FAIL;
        TestDecoder *Object = new TestDecoder;
        Object->Resource = CurrentResource;
        *Decoder = Object;
        Decodes++;
        return S_OK;
    }
    STDMETHOD(CreateFormatConverter)(IWICFormatConverter **Converter) override { *Converter = new TestConverter; return S_OK; }
    STDMETHOD(CreateBitmapScaler)(IWICBitmapScaler **Scaler) override { *Scaler = new TestScaler; return S_OK; }

    STDMETHOD(CreateDecoderFromFilename)(LPCWSTR, const GUID *, DWORD, WICDecodeOptions, IWICBitmapDecoder **) override { return E_NOTIMPL; }
    STDMETHOD(CreateDecoderFromFileHandle)(ULONG_PTR, const GUID *, WICDecodeOptions, IWICBitmapDecoder **) override { return E_NOTIMPL; }
    STDMETHOD(CreateComponentInfo)(REFCLSID, IWICComponentInfo **) override { return E_NOTIMPL; }
    STDMETHOD(CreateDecoder)(REFGUID, const GUID *, IWICBitmapDecoder **) override { return E_NOTIMPL; }
    STDMETHOD(CreateEncoder)(REFGUID, const GUID *, IWICBitmapEncoder **) override { return E_NOTIMPL; }
    STDMETHOD(CreatePalette)(IWICPalette **) override { return E_NOTIMPL; }
    STDMETHOD(CreateBitmapClipper)(IWICBitmapClipper **) override { return E_NOTIMPL; }
    STDMETHOD(CreateBitmapFlipRotator)(IWICBitmapFlipRotator **) override { return E_NOTIMPL; }
    STDMETHOD(CreateStream)(IWICStream **) override { return E_NOTIMPL; }
    STDMETHOD(CreateColorContext)(IWICColorContext **) override { return E_NOTIMPL; }
    STDMETHOD(CreateColorTransformer)(IWICColorTransform **) override { return E_NOTIMPL; }
    STDMETHOD(CreateBitmap)(UINT, UINT, REFWICPixelFormatGUID, WICBitmapCreateCacheOption, IWICBitmap **) override { return E_NOTIMPL; }
    STDMETHOD(CreateBitmapFromSource)(IWICBitmapSource *, WICBitmapCreateCacheOption, IWICBitmap **) override { return E_NOTIMPL; }
    STDMETHOD(CreateBitmapFromSourceRect)(IWICBitmapSource *, UINT, UINT, UINT, UINT, IWICBitmap **) override { return E_NOTIMPL; }
    STDMETHOD(CreateBitmapFromMemory)(UINT, UINT, REFWICPixelFormatGUID, UINT, UINT, BYTE *, IWICBitmap **) override { return E_NOTIMPL; }
    STDMETHOD(CreateBitmapFromHBITMAP)(HBITMAP, HPALETTE, WICBitmapAlphaChannelOption, IWICBitmap **) override { return E_NOTIMPL; }
    STDMETHOD(CreateBitmapFromHICON)(HICON, IWICBitmap **) override { return E_NOTIMPL; }
    STDMETHOD(CreateComponentEnumerator)(DWORD, DWORD, IEnumUnknown **) override { return E_NOTIMPL; }
    STDMETHOD(CreateFastMetadataEncoderFromDecoder)(IWICBitmapDecoder *, IWICFastMetadataEncoder **) override { return E_NOTIMPL; }
    STDMETHOD(CreateFastMetadataEncoderFromFrameDecode)(IWICBitmapFrameDecode *, IWICFastMetadataEncoder **) override { return E_NOTIMPL; }
    STDMETHOD(CreateQueryWriter)(REFGUID, const GUID *, IWICMetadataQueryWriter **) override { return E_NOTIMPL; }
    STDMETHOD(CreateQueryWriterFromReader)(IWICMetadataQueryReader *, const GUID *, IWICMetadataQueryWriter **) override { return E_NOTIMPL; }
};

extern "C" const GUID CLSID_WICImagingFactory = { 1 };
extern "C" const GUID IID_IWICImagingFactory = { 2 };
extern "C" const GUID GUID_WICPixelFormat32bppBGRA = { 3 };
HINSTANCE hExplorerInstance = (HINSTANCE)1;

extern "C" HRESULT WINAPI CoCreateInstance(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *Object)
{
    *Object = new TestFactory;
    return S_OK;
}

extern "C" HRSRC WINAPI FindResourceW(HMODULE, LPCWSTR Name, LPCWSTR) { return (HRSRC)Name; }
extern "C" HGLOBAL WINAPI LoadResource(HMODULE, HRSRC Resource) { return (HGLOBAL)Resource; }
extern "C" LPVOID WINAPI LockResource(HGLOBAL Resource) { return (LPVOID)Resource; }
extern "C" DWORD WINAPI SizeofResource(HMODULE, HRSRC) { return 1; }
extern "C" IStream * WINAPI SHCreateMemStream(const BYTE *Data, UINT)
{
    CurrentResource = (UINT)(ULONG_PTR)Data;
    return (IStream *)(IUnknown *)new TestFrame;
}

extern "C" HBITMAP WINAPI CreateDIBSection(HDC, const BITMAPINFO *Info, UINT, void **Bits, HANDLE, DWORD)
{
    TEST_BITMAP *Bitmap = new TEST_BITMAP();
    INT Width = Info->bmiHeader.biWidth, Height = -Info->bmiHeader.biHeight;

    CHECK(Width > 0 && Height > 0 && Info->bmiHeader.biBitCount == 32);
    Bitmap->Bits = new BYTE[Width * Height * 4]();
    Bitmap->Dib.dsBm.bmWidth = Width;
    Bitmap->Dib.dsBm.bmHeight = Height;
    Bitmap->Dib.dsBm.bmWidthBytes = Width * 4;
    Bitmap->Dib.dsBm.bmBitsPixel = 32;
    Bitmap->Dib.dsBm.bmBits = Bitmap->Bits;
    Bitmap->Dib.dsBmih = Info->bmiHeader;
    Bitmap->Dib.dsBmih.biHeight = Height;
    *Bits = Bitmap->Bits;
    LiveBitmaps++;
    return (HBITMAP)Bitmap;
}

extern "C" BOOL WINAPI DeleteObject(HGDIOBJ Object)
{
    TEST_BITMAP *Bitmap = (TEST_BITMAP *)Object;

    delete[] Bitmap->Bits;
    delete Bitmap;
    LiveBitmaps--;
    return TRUE;
}

extern "C" int WINAPI GetObjectW(HANDLE Object, int Size, LPVOID Buffer)
{
    CHECK(Size == sizeof(DIBSECTION));
    *(DIBSECTION *)Buffer = ((TEST_BITMAP *)Object)->Dib;
    return Size;
}

extern "C" HIMAGELIST WINAPI ImageList_Create(int Width, int Height, UINT, int, int)
{
    TEST_LIST *List = new TEST_LIST();

    CHECK(Width == Height);
    List->Size = Width;
    LiveLists++;
    return (HIMAGELIST)List;
}

extern "C" int WINAPI ImageList_Add(HIMAGELIST ImageList, HBITMAP Image, HBITMAP)
{
    TEST_LIST *List = (TEST_LIST *)ImageList;
    TEST_BITMAP *Bitmap = (TEST_BITMAP *)Image;

    CHECK(List->Count < LIST_IMAGES);
    CHECK(Bitmap->Dib.dsBm.bmWidth == List->Size && Bitmap->Dib.dsBm.bmHeight == List->Size);
    List->Images[List->Count] = new DWORD[List->Size * List->Size];
    memcpy(List->Images[List->Count], Bitmap->Bits, List->Size * List->Size * 4);
    return List->Count++;
}

extern "C" BOOL WINAPI ImageList_SetImageCount(HIMAGELIST ImageList, UINT Count)
{
    TEST_LIST *List = (TEST_LIST *)ImageList;

    while (List->Count > (INT)Count)
        delete[] List->Images[--List->Count];
    return TRUE;
}

extern "C" BOOL WINAPI ImageList_Destroy(HIMAGELIST ImageList)
{
    ImageList_SetImageCount(ImageList, 0);
    delete (TEST_LIST *)ImageList;
    LiveLists--;
    return TRUE;
}

extern "C" HANDLE WINAPI LoadImageW(HINSTANCE, LPCWSTR, UINT, int, int, UINT) { return NoIcon ? NULL : (HANDLE)1; }
extern "C" BOOL WINAPI DestroyIcon(HICON) { return TRUE; }
extern "C" int WINAPI ImageList_ReplaceIcon(HIMAGELIST ImageList, int Index, HICON)
{
    TEST_LIST *List = (TEST_LIST *)ImageList;

    CHECK(Index == -1);
    List->Images[List->Count] = new DWORD[1];
    return List->Count++;
}
extern "C" HIMAGELIST WINAPI ImageList_LoadImageW(HINSTANCE, LPCWSTR, int, int, COLORREF, UINT, UINT) { return NULL; }
extern "C" BOOL WINAPI ImageList_GetIconSize(HIMAGELIST, int *, int *) { return FALSE; }

extern "C" HMODULE WINAPI LoadLibraryW(LPCWSTR) { return NULL; }
extern "C" HMODULE WINAPI GetModuleHandleW(LPCWSTR) { return NULL; }
extern "C" DWORD WINAPI GetLastError(VOID) { return 0; }
extern "C" VOID WINAPI SetLastError(DWORD) {}
extern "C" LONG WINAPI RegOpenKeyExW(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY) { return ERROR_FILE_NOT_FOUND; }
extern "C" BOOL WINAPI IsThemeActive(void) { return Modern; }
extern "C" HTHEME WINAPI OpenThemeData(HWND, LPCWSTR) { return (HTHEME)1; }
extern "C" HRESULT WINAPI CloseThemeData(HTHEME) { return S_OK; }
extern "C" HRESULT WINAPI GetThemeBool(HTHEME, int, int, int, BOOL *Value) { *Value = TRUE; return S_OK; }
extern "C" HRESULT WINAPI GetThemeColor(HTHEME, int, int, int, COLORREF *Color) { *Color = Material; return S_OK; }
HRESULT ShellOpenTaskbarStyle(DWORD, HLNTSTYLE *) { return E_FAIL; }

extern "C" HDC WINAPI GetDC(HWND) { return NULL; }
extern "C" int WINAPI MulDiv(int Number, int Numerator, int Denominator) { return Number * Numerator / Denominator; }
extern "C" int WINAPI LoadStringW(HINSTANCE, UINT, LPWSTR, int) { return 0; }
extern "C" LRESULT WINAPI SendMessageW(HWND, UINT, WPARAM, LPARAM) { return 0; }
extern "C" int WINAPI GetWindowTextLengthW(HWND) { return 0; }
extern "C" BOOL WINAPI SetWindowTextW(HWND, LPCWSTR) { return TRUE; }
extern "C" int WINAPI GetSystemMetrics(int) { return 2; }
extern "C" BOOL WINAPI InvalidateRect(HWND, const RECT *, BOOL) { return TRUE; }

static VOID CheckList(CStartButton *Button, INT Size, BYTE White)
{
    static const UINT States[LIST_IMAGES] =
        { IDI_STARTORB, IDI_STARTORB_HOVER, IDI_STARTORB_PRESSED, IDI_STARTORB, IDI_STARTORB };
    TEST_LIST *List = (TEST_LIST *)Button->m_ImageList;

    CHECK(List != NULL);
    if (!List)
        return;
    CHECK(List->Size == Size);
    CHECK(List->Count == LIST_IMAGES);
    for (INT i = 0; i < List->Count; i++)
    {
        BYTE Color = White ? White : ResourceColor(States[i]);
        BOOL Straight = TRUE;

        for (INT p = 0; p < Size * Size; p++)
        {
            const BYTE *Pixel = (const BYTE *)&List->Images[i][p];

            if (Pixel[3] && (Pixel[0] != Color || Pixel[1] != Color || Pixel[2] != Color))
                Straight = FALSE;
        }
        CHECK(Straight);
        CHECK((List->Images[i][Size / 2 * Size + Size / 2] >> 24) == 255);
        CHECK(List->Images[i][0] == 0);
    }
}

static VOID Update(CStartButton *Button, const char *Name, UINT Expected)
{
    Decodes = ArtworkScales = 0;
    Button->UpdateThemeAppearance();
    printf("%s: %u decodes, %u scalings\n", Name, Decodes, ArtworkScales);
    CHECK(ArtworkScales == Expected);
    CHECK(Decodes == Expected);
}

int main()
{
    {
        CStartButton Button;

        Modern = TRUE;
        Material = RGB(255, 255, 255);
        Update(&Button, "modern taskbar, light", 3);
        CheckList(&Button, 42, 0);
        CHECK(Button.m_OrbSize == 42 && Button.m_bOrbIcon);
        for (UINT i = 0; i < _countof(Button.m_OrbSource); i++)
        {
            TEST_BITMAP *Source = (TEST_BITMAP *)Button.m_OrbSource[i];
            CHECK(Source && Source->Dib.dsBm.bmWidth == 168);
            CHECK(Source && Source->Bits[(84 * 168 + 84) * 4] == ResourceColor(IDI_STARTORB + i));
        }
        CHECK(LiveBitmaps == 3 && LiveLists == 1);

        Update(&Button, "nothing changed", 0);

        Material = RGB(0, 0, 0);
        Update(&Button, "modern taskbar, dark", 3);
        CheckList(&Button, 42, 255);
        CHECK(LiveBitmaps == 3 && LiveLists == 1);

        Modern = FALSE;
        Update(&Button, "classic taskbar", 3);
        CheckList(&Button, 20, 0);
        CHECK(Button.m_OrbSize == 0 && !Button.m_OrbSource[0]);
        CHECK(LiveBitmaps == 0 && LiveLists == 1);
    }
    CHECK(LiveBitmaps == 0 && LiveLists == 0);

    {
        CStartButton Button;

        Modern = TRUE;
        Material = RGB(255, 255, 255);
        FailResource = IDI_STARTORB_HOVER;
        Button.UpdateThemeAppearance();
        CHECK(Button.m_ImageList && ((TEST_LIST *)Button.m_ImageList)->Count == 1);
        CHECK(Button.m_OrbSource[0] && !Button.m_OrbSource[1] && Button.m_OrbSource[2]);
    }
    CHECK(LiveBitmaps == 0 && LiveLists == 0);

    {
        CStartButton Button;

        FailResource = IDI_STARTORB;
        Button.UpdateThemeAppearance();
        CHECK(Button.m_ImageList && ((TEST_LIST *)Button.m_ImageList)->Count == 1);
        CHECK(!Button.m_OrbSource[0] && !Button.m_OrbSource[1] && !Button.m_OrbSource[2] && !Button.m_OrbSize);
    }
    CHECK(LiveBitmaps == 0 && LiveLists == 0);

    {
        CStartButton Button;

        NoIcon = TRUE;
        Button.UpdateThemeAppearance();
        CHECK(!Button.m_ImageList && !Button.m_bOrbIcon && !Button.m_OrbSize);
        CHECK(!Button.m_OrbSource[0] && !Button.m_OrbSource[1] && !Button.m_OrbSource[2]);
    }
    CHECK(LiveBitmaps == 0 && LiveLists == 0);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
