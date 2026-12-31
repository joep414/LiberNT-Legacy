/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Direct3D 9 swap chains recreated after a window resize reach the screen
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define RESIZE_X 160
#define RESIZE_Y 135
#define RESIZE_CX 480
#define RESIZE_CY 282
#define RESIZE_SMALL_CY 157

#define RESIZE_HANG_GUARD_MS 10000

static void ResizeDrain(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
}

static COLORREF ResizeScreenPixel(int X, int Y)
{
    HDC Screen = GetDC(NULL);
    COLORREF Pixel = GetPixel(Screen, RESIZE_X + X, RESIZE_Y + Y);

    ReleaseDC(NULL, Screen);
    return Pixel;
}

static COLORREF ResizeWaitPixel(int X, int Y, COLORREF Expected)
{
    DWORD Start = GetTickCount();
    COLORREF Pixel;

    for (;;)
    {
        Pixel = ResizeScreenPixel(X, Y);
        if (Pixel == Expected || GetTickCount() - Start >= RESIZE_HANG_GUARD_MS)
            return Pixel;
        ResizeDrain();
        Sleep(10);
    }
}

static IDirect3DSwapChain9 *ResizeCreateChain(IDirect3DDevice9 *Device, HWND Window, UINT Cx, UINT Cy)
{
    D3DPRESENT_PARAMETERS Params;
    IDirect3DSwapChain9 *Chain = NULL;
    HRESULT hr;

    ZeroMemory(&Params, sizeof(Params));
    Params.BackBufferWidth = Cx;
    Params.BackBufferHeight = Cy;
    Params.BackBufferFormat = D3DFMT_X8R8G8B8;
    Params.BackBufferCount = 1;
    Params.SwapEffect = D3DSWAPEFFECT_COPY;
    Params.hDeviceWindow = Window;
    Params.Windowed = TRUE;
    Params.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    hr = IDirect3DDevice9_CreateAdditionalSwapChain(Device, &Params, &Chain);
    ok(hr == D3D_OK, "CreateAdditionalSwapChain(%u x %u) returned 0x%08lx\n", Cx, Cy, hr);
    return SUCCEEDED(hr) ? Chain : NULL;
}

typedef struct
{
    float x, y, z, rhw;
    DWORD color;
} RESIZE_VERTEX;

static void ResizeRenderPresent(IDirect3DDevice9 *Device, IDirect3DSwapChain9 *Chain, HWND Window,
                                const RECT *Rect, D3DCOLOR Color, BOOL Draw)
{
    IDirect3DSurface9 *Back = NULL;
    D3DSURFACE_DESC Desc;
    RESIZE_VERTEX Quad[4];
    RECT Bounds;
    HRESULT hr;
    int i;

    hr = IDirect3DSwapChain9_GetBackBuffer(Chain, 0, D3DBACKBUFFER_TYPE_MONO, &Back);
    ok(hr == D3D_OK, "GetBackBuffer returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    if (!Draw)
    {
        hr = IDirect3DDevice9_ColorFill(Device, Back, Rect, Color);
        ok(hr == D3D_OK, "ColorFill returned 0x%08lx\n", hr);
    }
    else
    {
        IDirect3DSurface9_GetDesc(Back, &Desc);
        if (Rect != NULL)
            Bounds = *Rect;
        else
            SetRect(&Bounds, 0, 0, Desc.Width, Desc.Height);
        hr = IDirect3DDevice9_SetRenderTarget(Device, 0, Back);
        ok(hr == D3D_OK, "SetRenderTarget returned 0x%08lx\n", hr);
        hr = IDirect3DDevice9_BeginScene(Device);
        ok(hr == D3D_OK, "BeginScene returned 0x%08lx\n", hr);
        if (Rect == NULL)
        {
            hr = IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET, D3DCOLOR_ARGB(255, 0, 0, 0), 0.0f, 0);
            ok(hr == D3D_OK, "Clear returned 0x%08lx\n", hr);
        }
        for (i = 0; i < 4; i++)
        {
            Quad[i].x = (float)((i & 1) ? Bounds.right : Bounds.left) - 0.5f;
            Quad[i].y = (float)((i & 2) ? Bounds.bottom : Bounds.top) - 0.5f;
            Quad[i].z = 0.0f;
            Quad[i].rhw = 1.0f;
            Quad[i].color = Color;
        }
        IDirect3DDevice9_SetRenderState(Device, D3DRS_CULLMODE, D3DCULL_NONE);
        IDirect3DDevice9_SetRenderState(Device, D3DRS_ZENABLE, D3DZB_FALSE);
        IDirect3DDevice9_SetRenderState(Device, D3DRS_LIGHTING, FALSE);
        hr = IDirect3DDevice9_SetFVF(Device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
        ok(hr == D3D_OK, "SetFVF returned 0x%08lx\n", hr);
        hr = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Quad, sizeof(Quad[0]));
        ok(hr == D3D_OK, "DrawPrimitiveUP returned 0x%08lx\n", hr);
        hr = IDirect3DDevice9_EndScene(Device);
        ok(hr == D3D_OK, "EndScene returned 0x%08lx\n", hr);
    }
    IDirect3DSurface9_Release(Back);
    hr = IDirect3DSwapChain9_Present(Chain, Rect, Rect, Window, NULL, 0);
    ok(hr == D3D_OK, "Present returned 0x%08lx\n", hr);
    ResizeDrain();
}

typedef struct
{
    BOOL Hidden;
    HANDLE Ready;
    HANDLE Quit;
    HWND Window;
} RESIZE_OWNER;

static HWND ResizeCreateWindow(BOOL Hidden)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"D3D9SwapChainResize", NULL,
                                  WS_POPUP | (Hidden ? 0 : WS_VISIBLE), RESIZE_X, RESIZE_Y,
                                  RESIZE_CX, RESIZE_CY, NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    return Window;
}

static DWORD WINAPI ResizeOwnerThread(PVOID Parameter)
{
    RESIZE_OWNER *Owner = Parameter;
    MSG Msg;

    Owner->Window = ResizeCreateWindow(Owner->Hidden);
    SetEvent(Owner->Ready);
    while (MsgWaitForMultipleObjects(1, &Owner->Quit, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Msg);
            DispatchMessageW(&Msg);
        }
    }
    DestroyWindow(Owner->Window);
    return 0;
}

static IDirect3DDevice9 *ResizeCreateDevice(IDirect3D9 *D3D, HWND FocusWindow)
{
    D3DPRESENT_PARAMETERS Params;
    IDirect3DDevice9 *Device = NULL;
    HRESULT hr;

    ZeroMemory(&Params, sizeof(Params));
    Params.BackBufferWidth = 1;
    Params.BackBufferHeight = 1;
    Params.BackBufferFormat = D3DFMT_X8R8G8B8;
    Params.BackBufferCount = 1;
    Params.SwapEffect = D3DSWAPEFFECT_DISCARD;
    Params.hDeviceWindow = FocusWindow;
    Params.Windowed = TRUE;
    hr = IDirect3D9_CreateDevice(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, FocusWindow,
                                 D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED |
                                 D3DCREATE_FPU_PRESERVE, &Params, &Device);
    ok(hr == D3D_OK, "CreateDevice returned 0x%08lx\n", hr);
    return SUCCEEDED(hr) ? Device : NULL;
}

static void TestSwapChainResize(IDirect3D9 *D3D, BOOL KeepOldChain, BOOL PresentFirst, BOOL Draw,
                                BOOL Hidden, BOOL CrossThread, BOOL DeviceOnWindow)
{
    IDirect3DSwapChain9 *Chain, *OldChain = NULL;
    IDirect3DDevice9 *Device;
    RESIZE_OWNER Owner = {0};
    HANDLE Thread = NULL;
    RECT Dirty = {40, 100, 140, 110};
    COLORREF Pixel;
    HWND Window;

    winetest_push_context("keep %d first %d draw %d hidden %d thread %d device %d", KeepOldChain,
                          PresentFirst, Draw, Hidden, CrossThread, DeviceOnWindow);
    if (CrossThread)
    {
        Owner.Hidden = Hidden;
        Owner.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
        Owner.Quit = CreateEventW(NULL, TRUE, FALSE, NULL);
        Thread = CreateThread(NULL, 0, ResizeOwnerThread, &Owner, 0, NULL);
        ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
        WaitForSingleObject(Owner.Ready, INFINITE);
        Window = Owner.Window;
    }
    else
    {
        Window = ResizeCreateWindow(Hidden);
    }
    ResizeDrain();
    Device = ResizeCreateDevice(D3D, DeviceOnWindow ? Window : GetDesktopWindow());
    if (Device == NULL)
        goto Cleanup;

    Chain = ResizeCreateChain(Device, Window, RESIZE_CX, RESIZE_CY);
    if (Chain != NULL)
    {
        if (PresentFirst)
        {
            ResizeRenderPresent(Device, Chain, Window, NULL, D3DCOLOR_XRGB(0, 0, 255), Draw);
            Pixel = ResizeWaitPixel(440, 30, RGB(0, 0, 255));
            ok(Pixel == RGB(0, 0, 255), "first frame pixel is 0x%06lx\n", Pixel);
        }
        if (KeepOldChain)
            OldChain = Chain;
        else
            IDirect3DSwapChain9_Release(Chain);
    }

    SetWindowPos(Window, NULL, 0, 0, RESIZE_CX, RESIZE_SMALL_CY,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (Hidden)
    {
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        ResizeDrain();
    }
    Chain = ResizeCreateChain(Device, Window, RESIZE_CX, RESIZE_SMALL_CY);
    if (Chain != NULL)
    {
        ResizeRenderPresent(Device, Chain, Window, NULL, D3DCOLOR_XRGB(255, 255, 255), Draw);
        Pixel = ResizeWaitPixel(440, 30, RGB(255, 255, 255));
        ok(Pixel == RGB(255, 255, 255), "resized frame pixel is 0x%06lx\n", Pixel);
        Pixel = ResizeWaitPixel(20, 140, RGB(255, 255, 255));
        ok(Pixel == RGB(255, 255, 255), "resized frame bottom pixel is 0x%06lx\n", Pixel);

        ResizeRenderPresent(Device, Chain, Window, &Dirty, D3DCOLOR_XRGB(255, 0, 0), Draw);
        Pixel = ResizeWaitPixel(60, 105, RGB(255, 0, 0));
        ok(Pixel == RGB(255, 0, 0), "dirty rect pixel is 0x%06lx\n", Pixel);
        Pixel = ResizeScreenPixel(440, 30);
        ok(Pixel == RGB(255, 255, 255), "pixel outside the dirty rect is 0x%06lx\n", Pixel);
        IDirect3DSwapChain9_Release(Chain);
    }
    if (OldChain != NULL)
        IDirect3DSwapChain9_Release(OldChain);
    IDirect3DDevice9_Release(Device);

Cleanup:
    if (CrossThread)
    {
        SetEvent(Owner.Quit);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        CloseHandle(Owner.Ready);
        CloseHandle(Owner.Quit);
    }
    else
    {
        DestroyWindow(Window);
    }
    winetest_pop_context();
}

typedef struct
{
    IDirect3DDevice9 *Device;
    HWND Window;
    IDirect3DSwapChain9 *Chain;
} RESIZE_CREATOR;

static DWORD WINAPI ResizeCreatorThread(PVOID Parameter)
{
    RESIZE_CREATOR *Creator = Parameter;

    Creator->Chain = ResizeCreateChain(Creator->Device, Creator->Window, RESIZE_CX, RESIZE_CY);
    if (Creator->Chain != NULL)
        ResizeRenderPresent(Creator->Device, Creator->Chain, Creator->Window, NULL, D3DCOLOR_XRGB(0, 0, 255), FALSE);
    return 0;
}

/* A swap chain works on after the thread that created it has ended. */
static void TestSwapChainThread(IDirect3D9 *D3D)
{
    RESIZE_CREATOR Creator = {0};
    COLORREF Pixel;
    HANDLE Thread;

    Creator.Window = ResizeCreateWindow(FALSE);
    ResizeDrain();
    Creator.Device = ResizeCreateDevice(D3D, GetDesktopWindow());
    if (Creator.Device != NULL)
    {
        Thread = CreateThread(NULL, 0, ResizeCreatorThread, &Creator, 0, NULL);
        ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
        while (MsgWaitForMultipleObjects(1, &Thread, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
            ResizeDrain();
        CloseHandle(Thread);
        if (Creator.Chain != NULL)
        {
            Pixel = ResizeWaitPixel(440, 30, RGB(0, 0, 255));
            ok(Pixel == RGB(0, 0, 255), "pixel is 0x%06lx while the thread runs\n", Pixel);
            ResizeRenderPresent(Creator.Device, Creator.Chain, Creator.Window, NULL, D3DCOLOR_XRGB(255, 0, 0), FALSE);
            Pixel = ResizeWaitPixel(440, 30, RGB(255, 0, 0));
            ok(Pixel == RGB(255, 0, 0), "pixel is 0x%06lx after the thread has ended\n", Pixel);
            IDirect3DSwapChain9_Release(Creator.Chain);
        }
        IDirect3DDevice9_Release(Creator.Device);
    }
    DestroyWindow(Creator.Window);
}

static void ResizeEraseWindow(HWND Window)
{
    HDC hdc = GetDC(Window);
    RECT Rect;

    GetClientRect(Window, &Rect);
    FillRect(hdc, &Rect, GetStockObject(GRAY_BRUSH));
    ReleaseDC(Window, hdc);
}

/* Presenting by copy leaves the back buffer as it is, so that the same picture can be presented again. */
static void TestSwapChainPresentAgain(IDirect3D9 *D3D, UINT Cx, UINT Cy, const RECT *Rect)
{
    IDirect3DSwapChain9 *Chain;
    IDirect3DSurface9 *Back;
    IDirect3DDevice9 *Device;
    COLORREF Pixel;
    HWND Window;
    HRESULT hr;
    UINT i;

    winetest_push_context("%ux%u to %s", Cx, Cy, wine_dbgstr_rect(Rect));
    Window = ResizeCreateWindow(FALSE);
    ResizeDrain();
    Device = ResizeCreateDevice(D3D, GetDesktopWindow());
    Chain = Device ? ResizeCreateChain(Device, Window, Cx, Cy) : NULL;
    if (Chain != NULL)
    {
        hr = IDirect3DSwapChain9_GetBackBuffer(Chain, 0, D3DBACKBUFFER_TYPE_MONO, &Back);
        ok(hr == D3D_OK, "GetBackBuffer returned 0x%08lx\n", hr);
        hr = IDirect3DDevice9_ColorFill(Device, Back, NULL, D3DCOLOR_XRGB(255, 0, 0));
        ok(hr == D3D_OK, "ColorFill returned 0x%08lx\n", hr);
        IDirect3DSurface9_Release(Back);
        for (i = 0; i < 3; i++)
        {
            ResizeEraseWindow(Window);
            hr = IDirect3DSwapChain9_Present(Chain, NULL, Rect, NULL, NULL, 0);
            ok(hr == D3D_OK, "Present returned 0x%08lx\n", hr);
            Pixel = ResizeWaitPixel(300, 200, RGB(255, 0, 0));
            ok(Pixel == RGB(255, 0, 0), "pixel is 0x%06lx after present %u\n", Pixel, i);
        }
        IDirect3DSwapChain9_Release(Chain);
    }
    if (Device != NULL)
        IDirect3DDevice9_Release(Device);
    DestroyWindow(Window);
    winetest_pop_context();
}

/* A present to a part of the window leaves the rest of the window alone. */
static void TestSwapChainPresentPart(IDirect3D9 *D3D)
{
    static const RECT Part = {20, 10, 200, 150};
    IDirect3DSwapChain9 *Chain, *Next;
    IDirect3DSurface9 *Back;
    IDirect3DDevice9 *Device;
    COLORREF Erased, Pixel;
    HWND Window;
    HRESULT hr;
    UINT i;

    Window = ResizeCreateWindow(FALSE);
    ResizeDrain();
    Device = ResizeCreateDevice(D3D, GetDesktopWindow());
    Chain = Device ? ResizeCreateChain(Device, Window, RESIZE_CX, RESIZE_CY) : NULL;
    if (Chain != NULL)
    {
        hr = IDirect3DSwapChain9_GetBackBuffer(Chain, 0, D3DBACKBUFFER_TYPE_MONO, &Back);
        ok(hr == D3D_OK, "GetBackBuffer returned 0x%08lx\n", hr);
        hr = IDirect3DDevice9_ColorFill(Device, Back, NULL, D3DCOLOR_XRGB(255, 0, 0));
        ok(hr == D3D_OK, "ColorFill returned 0x%08lx\n", hr);
        hr = IDirect3DSwapChain9_Present(Chain, NULL, NULL, NULL, NULL, 0);
        ok(hr == D3D_OK, "Present returned 0x%08lx\n", hr);
        Pixel = ResizeWaitPixel(300, 200, RGB(255, 0, 0));
        ok(Pixel == RGB(255, 0, 0), "pixel is 0x%06lx\n", Pixel);

        hr = IDirect3DDevice9_ColorFill(Device, Back, NULL, D3DCOLOR_XRGB(0, 0, 255));
        ok(hr == D3D_OK, "ColorFill returned 0x%08lx\n", hr);
        /* A compositor may treat the first presents after GDI output in another way, so do some more. */
        for (i = 0; i < 24; i++)
        {
            if (i % 12 == 0)
                ResizeEraseWindow(Window);
            Erased = ResizeWaitPixel(300, 200, RGB(128, 128, 128));
            ok(Erased == RGB(128, 128, 128), "pixel is 0x%06lx after erasing the window\n", Erased);
            hr = IDirect3DSwapChain9_Present(Chain, NULL, &Part, NULL, NULL, 0);
            ok(hr == D3D_OK, "Present returned 0x%08lx\n", hr);
            Pixel = ResizeWaitPixel(100, 100, RGB(0, 0, 255));
            ok(Pixel == RGB(0, 0, 255), "pixel is 0x%06lx after present %u\n", Pixel, i);
            Sleep(30);
            Pixel = ResizeWaitPixel(300, 200, Erased);
            ok(Pixel == Erased, "pixel outside is 0x%06lx after present %u\n", Pixel, i);
            Pixel = ResizeWaitPixel(10, 100, Erased);
            ok(Pixel == Erased, "pixel on the left is 0x%06lx after present %u\n", Pixel, i);
        }

        /* Another swapchain takes over, as after a change of the size. */
        ResizeEraseWindow(Window);
        Erased = ResizeWaitPixel(300, 200, RGB(128, 128, 128));
        Next = ResizeCreateChain(Device, Window, 180, 140);
        Sleep(100);
        Pixel = ResizeWaitPixel(300, 200, Erased);
        ok(Pixel == Erased, "pixel outside is 0x%06lx after creating a swapchain\n", Pixel);
        if (Next != NULL)
        {
            IDirect3DSurface9 *NextBack;

            hr = IDirect3DSwapChain9_GetBackBuffer(Next, 0, D3DBACKBUFFER_TYPE_MONO, &NextBack);
            ok(hr == D3D_OK, "GetBackBuffer returned 0x%08lx\n", hr);
            hr = IDirect3DDevice9_ColorFill(Device, NextBack, NULL, D3DCOLOR_XRGB(0, 255, 0));
            ok(hr == D3D_OK, "ColorFill returned 0x%08lx\n", hr);
            IDirect3DSurface9_Release(NextBack);
            hr = IDirect3DSwapChain9_Present(Next, NULL, &Part, NULL, NULL, 0);
            ok(hr == D3D_OK, "Present returned 0x%08lx\n", hr);
            Pixel = ResizeWaitPixel(100, 100, RGB(0, 255, 0));
            ok(Pixel == RGB(0, 255, 0), "pixel is 0x%06lx after the present of another swapchain\n", Pixel);
            Pixel = ResizeWaitPixel(300, 200, Erased);
            ok(Pixel == Erased, "pixel outside is 0x%06lx after the present of another swapchain\n", Pixel);
            ResizeEraseWindow(Window);
            ResizeWaitPixel(300, 200, Erased);
            IDirect3DSwapChain9_Release(Next);
            Sleep(100);
            Pixel = ResizeWaitPixel(300, 200, Erased);
            ok(Pixel == Erased, "pixel outside is 0x%06lx after the release of a swapchain\n", Pixel);
        }

        /* And the next one can reach all of it again. */
        hr = IDirect3DSwapChain9_Present(Chain, NULL, NULL, NULL, NULL, 0);
        ok(hr == D3D_OK, "Present returned 0x%08lx\n", hr);
        Pixel = ResizeWaitPixel(300, 200, RGB(0, 0, 255));
        ok(Pixel == RGB(0, 0, 255), "pixel is 0x%06lx\n", Pixel);
        IDirect3DSurface9_Release(Back);

        /* The first one goes away before the other one presents. */
        ResizeEraseWindow(Window);
        ResizeWaitPixel(300, 200, Erased);
        Next = ResizeCreateChain(Device, Window, 180, 140);
        IDirect3DSwapChain9_Release(Chain);
        Sleep(100);
        Pixel = ResizeWaitPixel(300, 200, Erased);
        ok(Pixel == Erased, "pixel outside is 0x%06lx after the release of the first swapchain\n", Pixel);
        if (Next != NULL)
        {
            for (i = 0; i < 2; i++)
            {
                hr = IDirect3DSwapChain9_Present(Next, NULL, &Part, NULL, NULL, 0);
                ok(hr == D3D_OK, "Present returned 0x%08lx\n", hr);
                Sleep(100);
                Pixel = ResizeWaitPixel(300, 200, Erased);
                ok(Pixel == Erased, "pixel outside is 0x%06lx after present %u of the last swapchain\n", Pixel, i);
            }
            IDirect3DSwapChain9_Release(Next);
        }
    }
    if (Device != NULL)
        IDirect3DDevice9_Release(Device);
    DestroyWindow(Window);
}

START_TEST(swapchain_resize)
{
    static const RECT Part = {0, 0, 350, 250};
    IDirect3D9 *D3D;
    IDirect3DDevice9 *Device;
    WNDCLASSW Class = {0};

    D3D = Direct3DCreate9(D3D_SDK_VERSION);
    if (D3D == NULL)
    {
        skip("Direct3D 9 is not available\n");
        return;
    }
    Device = ResizeCreateDevice(D3D, GetDesktopWindow());
    if (Device == NULL)
    {
        skip("No Direct3D 9 HAL device\n");
        IDirect3D9_Release(D3D);
        return;
    }
    IDirect3DDevice9_Release(Device);

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"D3D9SwapChainResize";
    RegisterClassW(&Class);

    TestSwapChainResize(D3D, FALSE, TRUE, FALSE, FALSE, FALSE, FALSE);
    TestSwapChainResize(D3D, TRUE, TRUE, FALSE, FALSE, FALSE, FALSE);
    TestSwapChainResize(D3D, FALSE, TRUE, TRUE, FALSE, FALSE, FALSE);
    TestSwapChainResize(D3D, TRUE, FALSE, TRUE, FALSE, FALSE, FALSE);
    TestSwapChainResize(D3D, TRUE, FALSE, TRUE, TRUE, FALSE, FALSE);
    TestSwapChainResize(D3D, FALSE, TRUE, TRUE, FALSE, TRUE, FALSE);
    TestSwapChainResize(D3D, TRUE, FALSE, TRUE, TRUE, TRUE, FALSE);
    TestSwapChainResize(D3D, FALSE, TRUE, TRUE, FALSE, FALSE, TRUE);
    TestSwapChainResize(D3D, TRUE, FALSE, TRUE, TRUE, TRUE, TRUE);
    TestSwapChainResize(D3D, TRUE, FALSE, TRUE, TRUE, FALSE, TRUE);
    TestSwapChainResize(D3D, TRUE, FALSE, TRUE, FALSE, TRUE, TRUE);
    TestSwapChainResize(D3D, FALSE, FALSE, TRUE, FALSE, FALSE, TRUE);

    TestSwapChainThread(D3D);
    TestSwapChainPresentAgain(D3D, RESIZE_CX, RESIZE_CY, NULL);
    TestSwapChainPresentAgain(D3D, 100, 80, NULL);
    TestSwapChainPresentAgain(D3D, 100, 80, &Part);
    TestSwapChainPresentAgain(D3D, 350, 250, &Part);
    TestSwapChainPresentPart(D3D);

    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    IDirect3D9_Release(D3D);
}
