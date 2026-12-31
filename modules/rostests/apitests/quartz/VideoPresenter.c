/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Test for the default allocator-presenter of the Video Mixing Renderer 7
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <objbase.h>
#include <ddraw.h>
#include <strmif.h>
#include <uuids.h>
#include <evcode.h>
#include <vfwmsgs.h>

static LONG g_Events, g_DeviceEvents;
static COLORREF g_BorderColor;
static LONG g_Devices;

static HRESULT WINAPI Notify_QueryInterface(IVMRSurfaceAllocatorNotify *This, REFIID Iid, void **Out)
{
    *Out = This;
    return S_OK;
}

static ULONG WINAPI Notify_AddRef(IVMRSurfaceAllocatorNotify *This)
{
    return 2;
}

static ULONG WINAPI Notify_Release(IVMRSurfaceAllocatorNotify *This)
{
    return 1;
}

static HRESULT WINAPI Notify_AdviseSurfaceAllocator(IVMRSurfaceAllocatorNotify *This, DWORD_PTR Id,
                                                    IVMRSurfaceAllocator *Allocator)
{
    ok(FALSE, "Unexpected call\n");
    return S_OK;
}

static HRESULT WINAPI Notify_SetDDrawDevice(IVMRSurfaceAllocatorNotify *This, IDirectDraw7 *Device, HMONITOR Monitor)
{
    ok(Device != NULL, "Got no device\n");
    ok(Monitor != NULL, "Got no monitor\n");
    ++g_Devices;
    return S_OK;
}

static HRESULT WINAPI Notify_ChangeDDrawDevice(IVMRSurfaceAllocatorNotify *This, IDirectDraw7 *Device, HMONITOR Monitor)
{
    ok(FALSE, "Unexpected call\n");
    return S_OK;
}

static HRESULT WINAPI Notify_RestoreDDrawSurfaces(IVMRSurfaceAllocatorNotify *This)
{
    return S_OK;
}

static HRESULT WINAPI Notify_NotifyEvent(IVMRSurfaceAllocatorNotify *This, LONG Code, LONG_PTR Param1, LONG_PTR Param2)
{
    if (Code == EC_VMR_RENDERDEVICE_SET)
    {
        ok(Param1 == VMR_RENDER_DEVICE_VIDMEM || Param1 == VMR_RENDER_DEVICE_SYSMEM, "Got device %ld\n", (LONG)Param1);
        ++g_DeviceEvents;
        return S_OK;
    }
    ok(Code == EC_VMR_SURFACE_FLIPPED, "Got event 0x%lx\n", Code);
    ok(Param1 == S_OK, "Got hr 0x%lx\n", (LONG)Param1);
    ++g_Events;
    return S_OK;
}

static HRESULT WINAPI Notify_SetBorderColor(IVMRSurfaceAllocatorNotify *This, COLORREF Color)
{
    g_BorderColor = Color;
    return S_OK;
}

static IVMRSurfaceAllocatorNotifyVtbl g_NotifyVtbl =
{
    Notify_QueryInterface,
    Notify_AddRef,
    Notify_Release,
    Notify_AdviseSurfaceAllocator,
    Notify_SetDDrawDevice,
    Notify_ChangeDDrawDevice,
    Notify_RestoreDDrawSurfaces,
    Notify_NotifyEvent,
    Notify_SetBorderColor,
};
static IVMRSurfaceAllocatorNotify g_Notify = { &g_NotifyVtbl };

static void PumpMessages(void)
{
    MSG Msg;
    int i;

    for (i = 0; i < 10; ++i)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        Sleep(20);
    }
}

#define CheckPixel(Window, x, y, Expected) CheckPixel_(__LINE__, Window, x, y, Expected)
static void CheckPixel_(int Line, HWND Window, int x, int y, COLORREF Expected)
{
    POINT Point = { x, y };
    HDC hdc = GetDC(NULL);
    COLORREF Color;

    ClientToScreen(Window, &Point);
    Color = GetPixel(hdc, Point.x, Point.y);
    ReleaseDC(NULL, hdc);
    ok_(__FILE__, Line)(Color == Expected, "Got color 0x%06lx at %d,%d, expected 0x%06lx\n", Color, x, y, Expected);
}

static void Test_NoSurface(IVMRWindowlessControl *Control, IVMRImagePresenter *Presenter, HWND Window)
{
    LONG Width, Height;
    RECT Source, Dest;
    COLORREF Color;
    BYTE *Image;
    DWORD Mode;
    HRESULT hr;
    HDC hdc;

    Mode = 9;
    hr = IVMRWindowlessControl_GetAspectRatioMode(Control, &Mode);
    ok(hr == S_OK && Mode == VMR_ARMODE_NONE, "Got hr 0x%lx, mode %lu\n", hr, Mode);
    hr = IVMRWindowlessControl_GetAspectRatioMode(Control, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    Color = 9;
    hr = IVMRWindowlessControl_GetBorderColor(Control, &Color);
    ok(hr == S_OK && Color == 0, "Got hr 0x%lx, color 0x%lx\n", hr, Color);
    hr = IVMRWindowlessControl_GetBorderColor(Control, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IVMRWindowlessControl_GetColorKey(Control, &Color);
    ok(hr == S_OK && Color == 0x100010, "Got hr 0x%lx, color 0x%lx\n", hr, Color);
    SetRect(&Source, 9, 9, 9, 9);
    Dest = Source;
    hr = IVMRWindowlessControl_GetVideoPosition(Control, &Source, &Dest);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(!Source.left && !Source.top && !Source.right && !Source.bottom, "Got %s\n", wine_dbgstr_rect(&Source));
    ok(!Dest.left && !Dest.top && !Dest.right && !Dest.bottom, "Got %s\n", wine_dbgstr_rect(&Dest));
    hr = IVMRWindowlessControl_GetVideoPosition(Control, NULL, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IVMRWindowlessControl_GetMinIdealVideoSize(Control, &Width, &Height);
    ok(hr == S_OK && Width == 1 && Height == 1, "Got hr 0x%lx, %ldx%ld\n", hr, Width, Height);
    hr = IVMRWindowlessControl_GetMinIdealVideoSize(Control, &Width, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IVMRWindowlessControl_GetMaxIdealVideoSize(Control, &Width, &Height);
    ok(hr == S_OK && Width > 320 && Height > 240, "Got hr 0x%lx, %ldx%ld\n", hr, Width, Height);
    hr = IVMRWindowlessControl_GetCurrentImage(Control, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    hr = IVMRWindowlessControl_GetCurrentImage(Control, &Image);
    ok(hr == E_FAIL, "Got hr 0x%lx\n", hr);
    hdc = GetDC(Window);
    hr = IVMRWindowlessControl_RepaintVideo(Control, Window, hdc);
    ok(hr == VFW_E_BUFFER_NOTSET, "Got hr 0x%lx\n", hr);
    ReleaseDC(Window, hdc);
    hr = IVMRWindowlessControl_DisplayModeChanged(Control);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IVMRImagePresenter_StartPresenting(Presenter, 0);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IVMRImagePresenter_StopPresenting(Presenter, 0);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IVMRImagePresenter_StopPresenting(Presenter, 0);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IVMRWindowlessControl_SetVideoClippingWindow(Control, NULL);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = IVMRWindowlessControl_SetVideoClippingWindow(Control, (HWND)(ULONG_PTR)0xdead);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = IVMRWindowlessControl_SetVideoClippingWindow(Control, Window);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    SetRect(&Source, 0, 0, 160, 120);
    SetRect(&Dest, 0, 0, 320, 240);
    hr = IVMRWindowlessControl_SetVideoPosition(Control, &Source, &Dest);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
}

START_TEST(VideoPresenter)
{
    BITMAPINFOHEADER Header = { sizeof(Header), 160, 120, 1, 32, BI_RGB }, *Image;
    DDBLTFX Fx = { sizeof(Fx) };
    VMRPRESENTATIONINFO Present = { 0 };
    VMRALLOCATIONINFO Info = { 0 };
    IVMRSurfaceAllocator *Allocator;
    IVMRWindowlessControl *Control;
    IVMRImagePresenter *Presenter;
    IDirectDrawSurface7 *Surface;
    WNDCLASSW Class = { 0 };
    RECT Source, Dest;
    COLORREF Color;
    DWORD Count, i;
    HWND Window;
    HRESULT hr;
    HDC hdc;

    CoInitialize(NULL);

    hr = CoCreateInstance(&CLSID_AllocPresenter, NULL, CLSCTX_INPROC_SERVER, &IID_IVMRSurfaceAllocator, (void **)&Allocator);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
    {
        skip("No presenter\n");
        return;
    }
    hr = IVMRSurfaceAllocator_QueryInterface(Allocator, &IID_IVMRWindowlessControl, (void **)&Control);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IVMRSurfaceAllocator_QueryInterface(Allocator, &IID_IVMRImagePresenter, (void **)&Presenter);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    Class.lpfnWndProc = DefWindowProcW;
    Class.lpszClassName = L"VideoPresenterTest";
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 100, 100, 320, 240,
                             NULL, NULL, NULL, NULL);
    PumpMessages();

    /* A player detaches from the presenter with NULL */
    hr = IVMRSurfaceAllocator_AdviseNotify(Allocator, NULL);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(g_Devices == 0, "Got %ld devices\n", g_Devices);
    hr = IVMRSurfaceAllocator_AdviseNotify(Allocator, &g_Notify);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(g_Devices == 1, "Got %ld devices\n", g_Devices);

    Test_NoSurface(Control, Presenter, Window);

    Info.dwFlags = AMAP_ALLOW_SYSMEM;
    Info.lpHdr = &Header;
    Info.dwMinBuffers = Info.dwMaxBuffers = 1;
    Info.szNativeSize.cx = Info.szAspectRatio.cx = 160;
    Info.szNativeSize.cy = Info.szAspectRatio.cy = 120;
    Count = 1;
    hr = IVMRSurfaceAllocator_AllocateSurface(Allocator, 0, &Info, &Count, &Surface);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (FAILED(hr))
    {
        skip("No surface\n");
        return;
    }
    ok(g_DeviceEvents == 1, "Got %ld events\n", g_DeviceEvents);
    hr = IVMRWindowlessControl_GetVideoPosition(Control, &Source, &Dest);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(!Source.left && !Source.top && Source.right == 160 && Source.bottom == 120, "Got %s\n", wine_dbgstr_rect(&Source));
    ok(IsRectEmpty(&Dest), "Got %s\n", wine_dbgstr_rect(&Dest));

    Present.lpSurf = Surface;
    Present.dwFlags = VMRSample_SyncPoint;
    Present.szAspectRatio = Info.szAspectRatio;
    Fx.dwFillColor = 0x0000ff00;

    /* Nothing is shown before there is a position */
    IDirectDrawSurface7_Blt(Surface, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &Fx);
    hr = IVMRImagePresenter_PresentImage(Presenter, 0, &Present);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(g_Events == 1, "Got %ld events\n", g_Events);
    PumpMessages();
    CheckPixel(Window, 160, 120, RGB(255, 255, 255));

    hr = IVMRImagePresenter_StartPresenting(Presenter, 0);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    SetRect(&Dest, 40, 30, 280, 210);
    hr = IVMRWindowlessControl_SetVideoPosition(Control, NULL, &Dest);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    /* The buffers may be flipped, so fill them all */
    for (i = 0; i < 3; ++i)
    {
        IDirectDrawSurface7_Blt(Surface, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &Fx);
        hr = IVMRImagePresenter_PresentImage(Presenter, 0, &Present);
        ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    }
    ok(g_Events == 4, "Got %ld events\n", g_Events);
    PumpMessages();
    CheckPixel(Window, 160, 120, RGB(0, 255, 0));
    CheckPixel(Window, 45, 35, RGB(0, 255, 0));
    CheckPixel(Window, 35, 120, RGB(255, 255, 255));
    CheckPixel(Window, 285, 120, RGB(255, 255, 255));
    CheckPixel(Window, 160, 25, RGB(255, 255, 255));
    CheckPixel(Window, 160, 215, RGB(255, 255, 255));

    hr = IVMRWindowlessControl_SetAspectRatioMode(Control, 7);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = IVMRWindowlessControl_SetAspectRatioMode(Control, VMR_ARMODE_LETTER_BOX);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IVMRWindowlessControl_SetBorderColor(Control, RGB(0, 0, 255));
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ok(g_BorderColor == RGB(0, 0, 255), "Got color 0x%lx\n", g_BorderColor);
    Color = 0;
    hr = IVMRWindowlessControl_GetBorderColor(Control, &Color);
    ok(hr == S_OK && Color == RGB(0, 0, 255), "Got hr 0x%lx, color 0x%lx\n", hr, Color);
    SetRect(&Dest, 0, 0, 320, 100);
    hr = IVMRWindowlessControl_SetVideoPosition(Control, NULL, &Dest);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    for (i = 0; i < 3; ++i)
    {
        IDirectDrawSurface7_Blt(Surface, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &Fx);
        IVMRImagePresenter_PresentImage(Presenter, 0, &Present);
    }
    PumpMessages();
    CheckPixel(Window, 20, 50, RGB(0, 0, 255));
    CheckPixel(Window, 300, 50, RGB(0, 0, 255));
    CheckPixel(Window, 160, 50, RGB(0, 255, 0));

    /* The last image is shown again, whatever the arguments are */
    hdc = GetDC(Window);
    PatBlt(hdc, 0, 0, 320, 240, BLACKNESS);
    GdiFlush();
    hr = IVMRWindowlessControl_RepaintVideo(Control, Window, hdc);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    PumpMessages();
    CheckPixel(Window, 20, 50, RGB(0, 0, 255));
    CheckPixel(Window, 160, 50, RGB(0, 255, 0));
    CheckPixel(Window, 160, 200, RGB(0, 0, 0));
    hr = IVMRWindowlessControl_RepaintVideo(Control, NULL, NULL);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    ReleaseDC(Window, hdc);

    /* A smaller picture leaves the rest of the window alone, also after one that filled it */
    hr = IVMRWindowlessControl_SetAspectRatioMode(Control, VMR_ARMODE_NONE);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    for (i = 0; i < 6; ++i)
    {
        if (!(i % 3))
        {
            SetRect(&Dest, 0, 0, i ? 100 : 320, i ? 100 : 240);
            hr = IVMRWindowlessControl_SetVideoPosition(Control, NULL, &Dest);
            ok(hr == S_OK, "Got hr 0x%lx\n", hr);
            hdc = GetDC(Window);
            PatBlt(hdc, 0, 0, 320, 240, WHITENESS);
            GdiFlush();
            ReleaseDC(Window, hdc);
        }
        IDirectDrawSurface7_Blt(Surface, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &Fx);
        IVMRImagePresenter_PresentImage(Presenter, 0, &Present);
        if (i % 3 == 2)
        {
            PumpMessages();
            CheckPixel(Window, 50, 50, RGB(0, 255, 0));
            CheckPixel(Window, 200, 200, i == 2 ? RGB(0, 255, 0) : RGB(255, 255, 255));
        }
    }

    SetRectEmpty(&Dest);
    hr = IVMRWindowlessControl_SetVideoPosition(Control, NULL, &Dest);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    SetRect(&Dest, 50, 50, 10, 10);
    hr = IVMRWindowlessControl_SetVideoPosition(Control, NULL, &Dest);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    hr = IVMRWindowlessControl_SetVideoPosition(Control, NULL, NULL);
    ok(hr == E_POINTER, "Got hr 0x%lx\n", hr);
    SetRect(&Source, 0, 0, 500, 500);
    hr = IVMRWindowlessControl_SetVideoPosition(Control, &Source, NULL);
    ok(hr == E_INVALIDARG, "Got hr 0x%lx\n", hr);
    SetRect(&Source, 10, 10, 50, 50);
    hr = IVMRWindowlessControl_SetVideoPosition(Control, &Source, NULL);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    hr = IVMRWindowlessControl_SetColorKey(Control, 0x123456);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IVMRWindowlessControl_GetColorKey(Control, &Color);
    ok(hr == S_OK && Color == 0x123456, "Got hr 0x%lx, color 0x%lx\n", hr, Color);

    Image = NULL;
    hr = IVMRWindowlessControl_GetCurrentImage(Control, (BYTE **)&Image);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    if (Image)
    {
        ok(Image->biSize == sizeof(*Image), "Got size %lu\n", Image->biSize);
        ok(Image->biWidth == 160 && Image->biHeight == 120, "Got %ldx%ld\n", Image->biWidth, Image->biHeight);
        ok(Image->biBitCount == 32 && Image->biCompression == BI_RGB, "Got %u bits, compression %lu\n",
           Image->biBitCount, Image->biCompression);
        ok(Image->biSizeImage == 76800, "Got image size %lu\n", Image->biSizeImage);
        ok((*(DWORD *)(Image + 1) & 0xffffff) == 0x00ff00, "Got pixel 0x%lx\n", *(DWORD *)(Image + 1));
        CoTaskMemFree(Image);
    }

    hr = IVMRImagePresenter_StopPresenting(Presenter, 0);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    /* The window may go away before the video ends */
    SetRect(&Dest, 0, 0, 320, 240);
    IVMRWindowlessControl_SetVideoPosition(Control, NULL, &Dest);
    DestroyWindow(Window);
    hr = IVMRImagePresenter_PresentImage(Presenter, 0, &Present);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);

    hr = IVMRSurfaceAllocator_FreeSurface(Allocator, 0);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    hr = IVMRSurfaceAllocator_AdviseNotify(Allocator, NULL);
    ok(hr == S_OK, "Got hr 0x%lx\n", hr);
    IVMRImagePresenter_Release(Presenter);
    IVMRWindowlessControl_Release(Control);
    ok(IVMRSurfaceAllocator_Release(Allocator) == 0, "The presenter is not freed\n");

    CoUninitialize();
}
